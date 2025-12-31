/**
 * @file ble_output.c
 * @brief BLE event output using NimBLE stack
 *
 * Implements BLE GATT server for customer detection notifications.
 * Uses NimBLE with security for macOS compatibility.
 */

#include "ble_output.h"
#include "esp_log.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs_flash.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "BLE";

// ============================================================================
// CONFIGURATION
// ============================================================================

#define DEVICE_NAME "ESP32-S3-MIC"

// Custom Service UUID: 4fafc201-1fb5-459e-8fcc-c5c9c331914b
static const ble_uuid128_t gatt_svr_svc_uuid =
    BLE_UUID128_INIT(0x4b, 0x91, 0x31, 0xc3, 0xc9, 0xc5, 0xcc, 0x8f, 0x9e, 0x45,
                     0xb5, 0x1f, 0x01, 0xc2, 0xaf, 0x4f);

// Event Characteristic UUID: beb5483e-36e1-4688-b7f5-ea07361b26a8
static const ble_uuid128_t gatt_svr_chr_uuid =
    BLE_UUID128_INIT(0xa8, 0x26, 0x1b, 0x36, 0x07, 0xea, 0xf5, 0xb7, 0x88, 0x46,
                     0xe1, 0x36, 0x3e, 0x48, 0xb5, 0xbe);

// ============================================================================
// STATE
// ============================================================================

static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_event_chr_val_handle;
static bool s_notify_enabled = false;

// ============================================================================
// GATT CALLBACKS
// ============================================================================

static int gatt_chr_access(uint16_t conn_handle, uint16_t attr_handle,
                           struct ble_gatt_access_ctxt *ctxt, void *arg);

static const struct ble_gatt_svc_def gatt_svr_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &gatt_svr_svc_uuid.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &gatt_svr_chr_uuid.u,
                    .access_cb = gatt_chr_access,
                    .val_handle = &s_event_chr_val_handle,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                },
                {0}, // End of characteristics
            },
    },
    {0}, // End of services
};

static int gatt_chr_access(uint16_t conn_handle, uint16_t attr_handle,
                           struct ble_gatt_access_ctxt *ctxt, void *arg) {
  // Handle read requests with a simple status message
  if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
    const char *status = "{\"status\":\"ready\"}";
    os_mbuf_append(ctxt->om, status, strlen(status));
  }
  return 0;
}

// ============================================================================
// GAP EVENT HANDLER
// ============================================================================

static void start_advertising(void);

static int gap_event_handler(struct ble_gap_event *event, void *arg) {
  switch (event->type) {
  case BLE_GAP_EVENT_CONNECT:
    if (event->connect.status == 0) {
      s_conn_handle = event->connect.conn_handle;
      ESP_LOGI(TAG, "BLE connected (handle=%d)", s_conn_handle);

      // Initiate security (pairing) for macOS
      ble_gap_security_initiate(s_conn_handle);
    } else {
      ESP_LOGW(TAG, "BLE connection failed (status=%d)", event->connect.status);
      start_advertising();
    }
    break;

  case BLE_GAP_EVENT_DISCONNECT:
    ESP_LOGI(TAG, "BLE disconnected (reason=%d)", event->disconnect.reason);
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_notify_enabled = false;
    start_advertising();
    break;

  case BLE_GAP_EVENT_SUBSCRIBE:
    s_notify_enabled = event->subscribe.cur_notify;
    ESP_LOGI(TAG, "BLE notify %s", s_notify_enabled ? "enabled" : "disabled");
    break;

  case BLE_GAP_EVENT_ENC_CHANGE:
    ESP_LOGI(TAG, "BLE encryption %s",
             event->enc_change.status == 0 ? "established" : "failed");
    break;

  case BLE_GAP_EVENT_REPEAT_PAIRING:
    // Delete old bond and allow re-pairing
    ble_gap_conn_find(event->repeat_pairing.conn_handle, NULL);
    return BLE_GAP_REPEAT_PAIRING_RETRY;

  default:
    break;
  }
  return 0;
}

// ============================================================================
// ADVERTISING
// ============================================================================

static void start_advertising(void) {
  struct ble_gap_adv_params adv_params = {0};
  struct ble_hs_adv_fields fields = {0};

  // Advertising data
  fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  fields.tx_pwr_lvl_is_present = 1;
  fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
  fields.name = (uint8_t *)DEVICE_NAME;
  fields.name_len = strlen(DEVICE_NAME);
  fields.name_is_complete = 1;

  ble_gap_adv_set_fields(&fields);

  // Advertising parameters
  adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
  adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

  int rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER,
                             &adv_params, gap_event_handler, NULL);
  if (rc != 0) {
    ESP_LOGE(TAG, "Failed to start advertising (rc=%d)", rc);
  } else {
    ESP_LOGI(TAG, "Advertising started as \"%s\"", DEVICE_NAME);
  }
}

// ============================================================================
// HOST SYNC CALLBACK
// ============================================================================

static void ble_host_task(void *param) {
  nimble_port_run();
  nimble_port_freertos_deinit();
}

static void on_host_sync(void) {
  int rc;

  // Use public address
  rc = ble_hs_util_ensure_addr(0);
  if (rc != 0) {
    ESP_LOGE(TAG, "Failed to configure BLE address");
    return;
  }

  // Set device name
  ble_svc_gap_device_name_set(DEVICE_NAME);

  // Start advertising
  start_advertising();
}

// ============================================================================
// PUBLIC FUNCTIONS
// ============================================================================

void ble_output_init(void) {
  ESP_LOGI(TAG, "Initializing BLE output (NimBLE)");

  // Initialize NVS (required for bonding)
  esp_err_t ret = nvs_flash_init();
  if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
      ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    ret = nvs_flash_init();
  }
  ESP_ERROR_CHECK(ret);

  // Initialize NimBLE
  ret = nimble_port_init();
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to init NimBLE (err=%d)", ret);
    return;
  }

  // Configure host
  ble_hs_cfg.sync_cb = on_host_sync;
  ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 0;
  ble_hs_cfg.sm_sc = 1; // Secure Connections for macOS

  // Initialize GATT services
  ble_svc_gap_init();
  ble_svc_gatt_init();

  int rc = ble_gatts_count_cfg(gatt_svr_svcs);
  if (rc != 0) {
    ESP_LOGE(TAG, "Failed to count GATT services");
    return;
  }

  rc = ble_gatts_add_svcs(gatt_svr_svcs);
  if (rc != 0) {
    ESP_LOGE(TAG, "Failed to add GATT services");
    return;
  }

  // Start NimBLE host task
  nimble_port_freertos_init(ble_host_task);

  ESP_LOGI(TAG, "BLE initialized, will advertise as \"%s\"", DEVICE_NAME);
}

void ble_send_customer_detected(void) {
  if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE || !s_notify_enabled) {
    ESP_LOGD(TAG, "No BLE client for CUSTOMER_DETECTED");
    return;
  }

  const char *json = "{\"type\":\"CUSTOMER_DETECTED\"}";
  struct os_mbuf *om = ble_hs_mbuf_from_flat(json, strlen(json));
  if (om == NULL) {
    ESP_LOGE(TAG, "Failed to allocate mbuf");
    return;
  }

  int rc = ble_gatts_notify_custom(s_conn_handle, s_event_chr_val_handle, om);
  if (rc != 0) {
    ESP_LOGE(TAG, "Notify failed (rc=%d)", rc);
  } else {
    ESP_LOGI(TAG, "BLE: CUSTOMER_DETECTED sent");
  }
}

void ble_send_customer_lost(void) {
  if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE || !s_notify_enabled) {
    ESP_LOGD(TAG, "No BLE client for CUSTOMER_LOST");
    return;
  }

  const char *json = "{\"type\":\"CUSTOMER_LOST\"}";
  struct os_mbuf *om = ble_hs_mbuf_from_flat(json, strlen(json));
  if (om == NULL) {
    ESP_LOGE(TAG, "Failed to allocate mbuf");
    return;
  }

  int rc = ble_gatts_notify_custom(s_conn_handle, s_event_chr_val_handle, om);
  if (rc != 0) {
    ESP_LOGE(TAG, "Notify failed (rc=%d)", rc);
  } else {
    ESP_LOGI(TAG, "BLE: CUSTOMER_LOST sent");
  }
}

bool ble_is_connected(void) { return s_conn_handle != BLE_HS_CONN_HANDLE_NONE; }
