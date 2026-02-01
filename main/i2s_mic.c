/**
 * @file i2s_mic.c
 * @brief I2S Microphone implementation
 */

#include "i2s_mic.h"
#include "config.h"
#include "driver/i2s_common.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h" // Required for pdMS_TO_TICKS
#include "freertos/projdefs.h"

static const char *TAG = "I2S_MIC";

// I2S channel handle
static i2s_chan_handle_t s_rx_handle = NULL;

esp_err_t i2s_mic_init(void) {
  ESP_LOGI(TAG, "Initializing dual INMP441 microphones...");
  ESP_LOGI(TAG, "  Front mic: L/R=GND (Left channel)");
  ESP_LOGI(TAG, "  Rear mic:  L/R=VDD (Right channel)");
  ESP_LOGI(TAG, "  Pins: SCK=%d, WS=%d, SD=%d", CFG_I2S_PIN_SCK, CFG_I2S_PIN_WS,
           CFG_I2S_PIN_SD);

  // Channel configuration with explicit DMA buffer settings
  // More DMA buffers = less chance of underrun
  i2s_chan_config_t chan_cfg =
      I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan_cfg.dma_desc_num = 6;    // 6 DMA descriptors
  chan_cfg.dma_frame_num = 256; // 256 samples per frame (Matches AFE chunk)

  esp_err_t ret = i2s_new_channel(&chan_cfg, NULL, &s_rx_handle);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to create I2S channel: %s", esp_err_to_name(ret));
    return ret;
  }

  // Standard mode configuration for INMP441
  // - Philips format (1-bit delay)
  // - 32-bit width (INMP441 sends 24-bit left-aligned)
  // - Stereo mode (both mics share the bus)
  i2s_std_config_t std_cfg = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(CFG_SAMPLE_RATE),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT,
                                                      I2S_SLOT_MODE_STEREO),
      .gpio_cfg =
          {
              .mclk = I2S_GPIO_UNUSED,
              .bclk = CFG_I2S_PIN_SCK,
              .ws = CFG_I2S_PIN_WS,
              .dout = I2S_GPIO_UNUSED,
              .din = CFG_I2S_PIN_SD,
              .invert_flags = {.mclk_inv = false,
                               .bclk_inv = false,
                               .ws_inv = false},
          },
  };

  ret = i2s_channel_init_std_mode(s_rx_handle, &std_cfg);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to init I2S channel: %s", esp_err_to_name(ret));
    return ret;
  }

  ret = i2s_channel_enable(s_rx_handle);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to enable I2S channel: %s", esp_err_to_name(ret));
    return ret;
  }

  ESP_LOGI(TAG, "I2S initialized successfully");
  return ESP_OK;
}

esp_err_t i2s_mic_read(int32_t *buffer, size_t buffer_size, size_t *bytes_read,
                       uint32_t timeout_ms) {
  return i2s_channel_read(s_rx_handle, buffer, buffer_size, bytes_read,
                          pdMS_TO_TICKS(timeout_ms));
}

void i2s_mic_deinit(void) {
  if (s_rx_handle != NULL) {
    i2s_channel_disable(s_rx_handle);
    i2s_del_channel(s_rx_handle);
    s_rx_handle = NULL;
    ESP_LOGI(TAG, "I2S deinitialized");
  }
}
