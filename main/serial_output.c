/**
 * @file serial_output.c
 * @brief Serial JSON output implementation
 */

#include "serial_output.h"
#include "config.h"
#include "driver/uart.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "SERIAL";

void serial_output_init(void) {
  uart_config_t uart_config = {
      .baud_rate = CFG_SERIAL_BAUD,
      .data_bits = UART_DATA_8_BITS,
      .parity = UART_PARITY_DISABLE,
      .stop_bits = UART_STOP_BITS_1,
      .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
      .source_clk = UART_SCLK_DEFAULT,
  };

  ESP_ERROR_CHECK(uart_driver_install(CFG_SERIAL_UART_NUM, 256, 0, 0, NULL, 0));
  ESP_ERROR_CHECK(uart_param_config(CFG_SERIAL_UART_NUM, &uart_config));
  ESP_ERROR_CHECK(uart_set_pin(CFG_SERIAL_UART_NUM, CFG_SERIAL_TX_PIN,
                               UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE,
                               UART_PIN_NO_CHANGE));

  ESP_LOGI(TAG, "Serial output initialized (UART%d, %d baud)",
           CFG_SERIAL_UART_NUM, CFG_SERIAL_BAUD);
}

void serial_send_customer_detected(void) {
  const char *json = "{\"type\":\"CUSTOMER_DETECTED\"}\n";
  uart_write_bytes(CFG_SERIAL_UART_NUM, json, strlen(json));
  ESP_LOGI(TAG, "Sent: CUSTOMER_DETECTED");
}

void serial_send_customer_lost(void) {
  const char *json = "{\"type\":\"CUSTOMER_LOST\"}\n";
  uart_write_bytes(CFG_SERIAL_UART_NUM, json, strlen(json));
  ESP_LOGI(TAG, "Sent: CUSTOMER_LOST");
}
