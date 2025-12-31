/**
 * @file pir_sensor.c
 * @brief Enhanced PIR sensor with multi-trigger + voice confirmation
 *
 * State machine prevents false alarms by requiring:
 * 1. Multiple PIR triggers within confirmation window
 * 2. Voice activity detection to confirm actual customer
 */

#include "pir_sensor.h"
#include "ble_output.h"
#include "config.h"
#include "driver/gpio.h"
#include "dsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "serial_output.h"

static const char *TAG = "PIR";

// ============================================================================
// STATE MACHINE
// ============================================================================

typedef enum {
  PIR_STATE_IDLE,           // No customer, waiting for motion
  PIR_STATE_MONITORING,     // Motion detected, counting triggers
  PIR_STATE_AWAITING_VOICE, // PIR confirmed, listening for voice
  PIR_STATE_ACTIVE          // Customer confirmed, session active
} pir_state_t;

static volatile pir_state_t s_state = PIR_STATE_IDLE;
static volatile int64_t s_first_trigger_time =
    0;                                          // Start of confirmation window
static volatile int64_t s_last_motion_time = 0; // For hold timer
static volatile int s_trigger_count = 0;        // PIR triggers in window
static volatile int64_t s_voice_detect_start =
    0; // When voice was first detected
static QueueHandle_t s_gpio_evt_queue = NULL;

// ============================================================================
// GPIO INTERRUPT HANDLER
// ============================================================================

static void IRAM_ATTR gpio_isr_handler(void *arg) {
  uint32_t gpio_num = (uint32_t)(uintptr_t)arg;
  xQueueSendFromISR(s_gpio_evt_queue, &gpio_num, NULL);
}

// ============================================================================
// HELPER FUNCTIONS
// ============================================================================

static int64_t get_time_ms(void) { return esp_timer_get_time() / 1000; }

static bool is_voice_detected(void) {
  float rms = dsp_get_current_rms();
  return rms > CFG_VOICE_DETECT_THRESHOLD;
}

// ============================================================================
// STATE MACHINE TASK
// ============================================================================

static void pir_task(void *arg) {
  uint32_t gpio_num;
  int64_t now;

  while (1) {
    // Check for GPIO interrupt events (non-blocking, 50ms timeout)
    bool got_trigger =
        xQueueReceive(s_gpio_evt_queue, &gpio_num, pdMS_TO_TICKS(50));
    now = get_time_ms();

    switch (s_state) {
    case PIR_STATE_IDLE:
      if (got_trigger) {
        // First motion - start monitoring
        s_state = PIR_STATE_MONITORING;
        s_first_trigger_time = now;
        s_trigger_count = 1;
        ESP_LOGI(TAG, "Motion detected - monitoring (1/%d)",
                 CFG_PIR_CONFIRM_TRIGGERS);
      }
      break;

    case PIR_STATE_MONITORING:
      if (got_trigger) {
        s_trigger_count++;
        ESP_LOGI(TAG, "Motion - trigger count: %d/%d", s_trigger_count,
                 CFG_PIR_CONFIRM_TRIGGERS);

        if (s_trigger_count >= CFG_PIR_CONFIRM_TRIGGERS) {
          // Enough triggers - now wait for voice
          s_state = PIR_STATE_AWAITING_VOICE;
          s_voice_detect_start = 0;
          ESP_LOGI(TAG, "PIR confirmed - awaiting voice...");
        }
      }

      // Check confirmation window timeout
      if (now - s_first_trigger_time > CFG_PIR_CONFIRM_WINDOW_MS) {
        // Timeout - reset (was just passerby)
        s_state = PIR_STATE_IDLE;
        s_trigger_count = 0;
        ESP_LOGD(TAG, "Monitoring timeout - back to idle");
      }
      break;

    case PIR_STATE_AWAITING_VOICE:
      // Keep processing PIR triggers to extend time
      if (got_trigger) {
        s_first_trigger_time = now; // Reset timeout
      }

      // Check for voice activity
      if (is_voice_detected()) {
        if (s_voice_detect_start == 0) {
          s_voice_detect_start = now;
        } else if (now - s_voice_detect_start >=
                   CFG_VOICE_CONFIRM_DURATION_MS) {
          // Sustained voice detected - CONFIRMED!
          s_state = PIR_STATE_ACTIVE;
          s_last_motion_time = now;
          serial_send_customer_detected();
          ble_send_customer_detected();
          ESP_LOGI(TAG, "*** CUSTOMER DETECTED (voice + PIR confirmed) ***");
        }
      } else {
        // Voice stopped - reset counter
        s_voice_detect_start = 0;
      }

      // Voice timeout - fall back to PIR-only after extended time
      if (now - s_first_trigger_time > CFG_VOICE_TIMEOUT_MS) {
        // No voice but sustained PIR - still activate (silent customer)
        if (s_trigger_count >= CFG_PIR_CONFIRM_TRIGGERS) {
          s_state = PIR_STATE_ACTIVE;
          s_last_motion_time = now;
          serial_send_customer_detected();
          ble_send_customer_detected();
          ESP_LOGI(TAG,
                   "*** CUSTOMER DETECTED (PIR only - silent customer) ***");
        } else {
          s_state = PIR_STATE_IDLE;
          s_trigger_count = 0;
          ESP_LOGD(TAG, "Voice timeout - back to idle");
        }
      }
      break;

    case PIR_STATE_ACTIVE:
      if (got_trigger) {
        // Motion while active - reset hold timer
        s_last_motion_time = now;
      }

      // Check hold timer expiry
      if (now - s_last_motion_time >= CFG_PIR_HOLD_TIME_MS) {
        // No motion for hold time - customer left
        s_state = PIR_STATE_IDLE;
        s_trigger_count = 0;
        s_voice_detect_start = 0;
        serial_send_customer_lost();
        ble_send_customer_lost();
        ESP_LOGI(TAG, "*** CUSTOMER LOST (no motion for %dms) ***",
                 CFG_PIR_HOLD_TIME_MS);
      }
      break;
    }
  }
}

// ============================================================================
// PUBLIC FUNCTIONS
// ============================================================================

void pir_init(void) {
  ESP_LOGI(TAG, "Initializing enhanced PIR sensor on GPIO%d", CFG_PIR_GPIO);
  ESP_LOGI(TAG, "Confirmation: %d triggers in %dms, voice timeout: %dms",
           CFG_PIR_CONFIRM_TRIGGERS, CFG_PIR_CONFIRM_WINDOW_MS,
           CFG_VOICE_TIMEOUT_MS);

  // Create queue for GPIO events
  s_gpio_evt_queue = xQueueCreate(10, sizeof(uint32_t));

  // Configure GPIO
  gpio_config_t io_conf = {
      .intr_type = GPIO_INTR_POSEDGE,
      .mode = GPIO_MODE_INPUT,
      .pin_bit_mask = (1ULL << CFG_PIR_GPIO),
      .pull_down_en = GPIO_PULLDOWN_ENABLE,
      .pull_up_en = GPIO_PULLUP_DISABLE,
  };
  gpio_config(&io_conf);

  // Install GPIO ISR service
  gpio_install_isr_service(0);
  gpio_isr_handler_add(CFG_PIR_GPIO, gpio_isr_handler,
                       (void *)(uintptr_t)CFG_PIR_GPIO);

  // Start state machine task
  xTaskCreate(pir_task, "pir_task", 4096, NULL, 5, NULL);

  ESP_LOGI(TAG, "Enhanced PIR sensor initialized");
}

bool pir_is_customer_present(void) { return s_state == PIR_STATE_ACTIVE; }

uint32_t pir_get_idle_time_ms(void) {
  if (s_state != PIR_STATE_ACTIVE) {
    return UINT32_MAX;
  }
  int64_t now = get_time_ms();
  return (uint32_t)(now - s_last_motion_time);
}
