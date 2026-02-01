/**
 * @file presence_sensor.c
 * @brief Unified Presence Detection Implementation
 */

#include "presence_sensor.h"
#include "config.h"
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "serial_output.h"
#include <inttypes.h>

static const char *TAG = "PRESENCE";

// State Machine
typedef enum {
  PRESENCE_IDLE,     // No motion/presence
  PRESENCE_MONITOR,  // Potential presence (counting triggers/measuring)
  PRESENCE_CONFIRMED // Presence confirmed (customer is here)
} presence_state_t;

static presence_state_t s_state = PRESENCE_IDLE;
static int64_t s_last_trigger_time = 0;
static int64_t s_voice_last_detected = 0;
static int s_trigger_count = 0;
static bool s_customer_present = false;

// ============================================================================
// PIR / LD2410 (GPIO Mode) Logic
// ============================================================================

static QueueHandle_t s_gpio_evt_queue = NULL;

static void IRAM_ATTR gpio_isr_handler(void *arg) {
  uint32_t gpio_num = (uint32_t)arg;
  xQueueSendFromISR(s_gpio_evt_queue, &gpio_num, NULL);
}

// ============================================================================
// Ultrasonic Logic (HC-SR04)
// ============================================================================

#if (CFG_ACTIVE_SENSOR_TYPE == SENSOR_TYPE_ULTRASONIC)
static volatile int64_t s_echo_start_time = 0;
static volatile int64_t s_echo_end_time = 0;
static volatile bool s_echo_received = false;

static void IRAM_ATTR us_echo_isr_handler(void *arg) {
  if (gpio_get_level(CFG_US_ECHO_GPIO)) {
    s_echo_start_time = esp_timer_get_time();
  } else {
    s_echo_end_time = esp_timer_get_time();
    s_echo_received = true;
  }
}

static float us_measure_distance(void) {
  // Trigger Pulse (10us)
  gpio_set_level(CFG_US_TRIG_GPIO, 1);
  esp_rom_delay_us(10);
  gpio_set_level(CFG_US_TRIG_GPIO, 0);

  // Wait for Echo (Timeout 30ms ~ 5m)
  s_echo_received = false;
  int timeout_us = 30000;
  int waited = 0;

  while (!s_echo_received && waited < timeout_us) {
    esp_rom_delay_us(100);
    waited += 100;
  }

  if (s_echo_received) {
    int64_t pulse_width = s_echo_end_time - s_echo_start_time;
    // Dist = (Time * 34300 cm/s) / 2
    // Time in us, so Speed = 0.0343 cm/us
    float dist_cm = (float)pulse_width * 0.0343f / 2.0f;
    return dist_cm;
  }
  return -1.0f; // Timeout/Error
}
#endif

// ============================================================================
// Main Task
// ============================================================================

static void presence_task(void *arg) {
  ESP_LOGI(TAG, "Presence monitoring task started");

  while (1) {
    int64_t now = esp_timer_get_time() / 1000; // ms
    bool triggers_detected = false;

#if (CFG_ACTIVE_SENSOR_TYPE == SENSOR_TYPE_ULTRASONIC)
    // Ultrasonic Mode: Active Pinging
    float dist = us_measure_distance();
    if (dist > 0 && dist < CFG_US_MAX_DIST_CM) {
      triggers_detected = true;
      // Simple debounce: If < max_dist, count as trigger
      // ESP_LOGI(TAG, "Object at %.1f cm", dist);
    }
    vTaskDelay(pdMS_TO_TICKS(CFG_US_CHECK_INTERVAL_MS));
#else
    // PIR / LD2410 Mode: Wait for GPIO Interrupt
    uint32_t io_num;
    if (xQueueReceive(s_gpio_evt_queue, &io_num, pdMS_TO_TICKS(1000))) {
      // Got a trigger!
      triggers_detected = true;
    }
#endif

    // --- Unified Presence Logic ---

    // 1. Debounce Triggers
    if (triggers_detected) {
      if (now - s_last_trigger_time > CFG_PIR_DEBOUNCE_MS) {
        s_trigger_count++;
        s_last_trigger_time = now;
        ESP_LOGI(TAG, "Motion/Presence Triggered! Count: %d/%d",
                 s_trigger_count, CFG_PIR_CONFIRM_TRIGGERS);
      }
    }

    // 2. State Machine
    switch (s_state) {
    case PRESENCE_IDLE:
      if (s_trigger_count > 0) {
        s_state = PRESENCE_MONITOR;
        ESP_LOGI(TAG, "Monitoring potential presence...");
      }
      break;

    case PRESENCE_MONITOR:
      // Confirm if triggers reached threshold
      if (s_trigger_count >= CFG_PIR_CONFIRM_TRIGGERS) {
        s_state = PRESENCE_CONFIRMED;
        s_customer_present = true;
        ESP_LOGI(TAG, "CONFIRMED: Customer Present!");
        serial_send_customer_detected();
        s_voice_last_detected = now; // Reset timeout
      }
      // Reset if no triggers for a while
      else if (now - s_last_trigger_time > CFG_PIR_CONFIRM_WINDOW_MS) {
        s_state = PRESENCE_IDLE;
        s_trigger_count = 0;
        ESP_LOGI(TAG, "Monitoring timed out. Reset.");
      }
      break;

    case PRESENCE_CONFIRMED:
      // Check for timeout (No voice + No motion for HOLD_TIME)
      // Note: For LD2410/Ultrasonic, "Triggers" happen continuously if present.
      // So s_last_trigger_time keeps updating, preventing timeout.
      // For PIR, triggers stop if still -> Timeout happens.

      bool timed_out = (now - s_last_trigger_time > CFG_PIR_HOLD_TIME_MS) &&
                       (now - s_voice_last_detected > CFG_PIR_HOLD_TIME_MS);

      if (timed_out) {
        s_state = PRESENCE_IDLE;
        s_customer_present = false;
        s_trigger_count = 0;
        ESP_LOGI(TAG, "Customer LOST (Timeout)");
        serial_send_customer_lost();
      }
      break;
    }
  }
}

// ============================================================================
// Public API
// ============================================================================

void presence_sensor_init(void) {
  if (CFG_ACTIVE_SENSOR_TYPE == SENSOR_TYPE_ULTRASONIC) {
#if (CFG_ACTIVE_SENSOR_TYPE == SENSOR_TYPE_ULTRASONIC) // Guard for compile
    ESP_LOGI(TAG, "Initializing Ultrasonic Sensor (Trig=%d, Echo=%d)",
             CFG_US_TRIG_GPIO, CFG_US_ECHO_GPIO);

    gpio_config_t io_conf = {0};
    // Trig: Output
    io_conf.intr_type = GPIO_INTR_DISABLE;
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << CFG_US_TRIG_GPIO);
    gpio_config(&io_conf);
    gpio_set_level(CFG_US_TRIG_GPIO, 0);

    // Echo: Input with interrupt
    io_conf.intr_type = GPIO_INTR_ANYEDGE;
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pin_bit_mask = (1ULL << CFG_US_ECHO_GPIO);
    io_conf.pull_down_en = 0;
    io_conf.pull_up_en = 0;
    gpio_config(&io_conf);

    gpio_install_isr_service(0);
    gpio_isr_handler_add(CFG_US_ECHO_GPIO, us_echo_isr_handler, NULL);
#endif
  } else {
    // PIR or LD2410 (GPIO Mode)
    int gpio_pin = (CFG_ACTIVE_SENSOR_TYPE == SENSOR_TYPE_LD2410)
                       ? CFG_LD2410_GPIO
                       : CFG_PIR_GPIO;

    const char *type_name =
        (CFG_ACTIVE_SENSOR_TYPE == SENSOR_TYPE_LD2410) ? "LD2410" : "PIR";
    ESP_LOGI(TAG, "Initializing %s Sensor (GPIO=%d)", type_name, gpio_pin);

    s_gpio_evt_queue = xQueueCreate(10, sizeof(uint32_t));

    gpio_config_t io_conf = {0};
    io_conf.intr_type = GPIO_INTR_POSEDGE; // Trigger on High (Motion/Presence)
    io_conf.pin_bit_mask = (1ULL << gpio_pin);
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pull_down_en = 1; // Default Pull-down
    gpio_config(&io_conf);

    gpio_install_isr_service(0);
    gpio_isr_handler_add(gpio_pin, gpio_isr_handler, (void *)gpio_pin);
  }

  xTaskCreate(presence_task, "presence_task", 4096, NULL, 5, NULL);
}

bool presence_sensor_exists(void) { return s_customer_present; }

void presence_sensor_confirm_voice(void) {
  s_voice_last_detected = esp_timer_get_time() / 1000;
  if (s_customer_present) {
    // Reset hold timer if we hear voice
    // (Handled effectively by updating s_voice_last_detected)
  }
}
