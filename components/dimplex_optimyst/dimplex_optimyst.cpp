#include "dimplex_optimyst.h"

#ifdef USE_ESP32

#include "esphome/components/esp32_ble/ble.h"
#include "esphome/core/log.h"

#include <esp_err.h>
#include <cstring>

namespace esphome {
namespace dimplex_optimyst {

static const char *const TAG = "dimplex_optimyst";
static constexpr uint32_t EVENT_TIMEOUT_MS = 2000;

// Preserve the exact captured Penngrove/PNN20 six-button remote frame.
// Flags + manufacturer-specific AD: "Optimyst" <cmd> 05.
static const uint8_t DIMPLEX_TEMPLATE[15] = {
    0x02, 0x01, 0x04,
    0x0B, 0xFF, 0x4F, 0x70,
    0x74, 0x69, 0x6D, 0x79, 0x73, 0x74,
    0x00, 0x05,
};
static constexpr size_t CMD_INDEX = 13;

void DimplexOptimyst::setup() {
  std::memcpy(this->raw_adv_, DIMPLEX_TEMPLATE, sizeof(DIMPLEX_TEMPLATE));
  // BLE legacy advertising intervals are specified in 0.625 ms units.
  this->params_.adv_int_min = static_cast<uint16_t>(this->min_interval_ * 8 / 5);
  this->params_.adv_int_max = static_cast<uint16_t>(this->max_interval_ * 8 / 5);
  this->params_.adv_type = ADV_TYPE_NONCONN_IND;
  this->params_.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
  this->params_.channel_map = ADV_CHNL_ALL;
  this->params_.adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
}

void DimplexOptimyst::dump_config() {
  ESP_LOGCONFIG(TAG, "Dimplex Opti-Myst (event-confirmed advertising):");
  ESP_LOGCONFIG(TAG, "  Address type: PUBLIC (configured Bluetooth MAC)");
  ESP_LOGCONFIG(TAG, "  Interval: %u-%u ms", (unsigned) this->min_interval_,
                (unsigned) this->max_interval_);
  if (this->has_tx_power_)
    ESP_LOGCONFIG(TAG, "  Requested TX power index: %d", (int) this->tx_power_);
  else
    ESP_LOGCONFIG(TAG, "  TX power: existing controller setting");
}

float DimplexOptimyst::get_setup_priority() const {
  return setup_priority::AFTER_BLUETOOTH;
}

void DimplexOptimyst::reset_() {
  this->cancel_timeout("dimplex_event");
  this->cancel_timeout("dimplex_stop");
  this->state_ = State::IDLE;
}

void DimplexOptimyst::ble_before_disabled_event_handler() {
  // The BLE stack is being torn down; pending GAP events and timers no
  // longer describe a valid advertising session.
  this->reset_();
}

void DimplexOptimyst::fault_(const char *stage) {
  this->cancel_timeout("dimplex_event");
  this->cancel_timeout("dimplex_stop");
  this->state_ = State::FAULT;
  ESP_LOGE(TAG, "%s: advertising state uncertain; restart or disable/re-enable BLE", stage);
  // Best effort stop. Do not accept new commands after a lost event:
  // a late completion could otherwise be mistaken for a new command.
  esp_err_t err = esp_ble_gap_stop_advertising();
  if (err != ESP_OK)
    ESP_LOGW(TAG, "Recovery stop request: %s", esp_err_to_name(err));
}

void DimplexOptimyst::arm_event_timeout_(State expected, const char *stage) {
  this->set_timeout("dimplex_event", EVENT_TIMEOUT_MS, [this, expected, stage]() {
    if (this->state_ == expected)
      this->fault_(stage);
  });
}

void DimplexOptimyst::send_command(uint8_t cmd, uint32_t duration_ms) {
  if (this->state_ != State::IDLE) {
    ESP_LOGW(TAG, "Command 0x%02X rejected: busy or faulted (state %u)",
             cmd, (unsigned) this->state_);
    return;
  }
  if (duration_ms == 0) {
    ESP_LOGW(TAG, "Command 0x%02X rejected: zero duration", cmd);
    return;
  }
  if (esp32_ble::global_ble == nullptr || !esp32_ble::global_ble->is_active() ||
      esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_ENABLED) {
    ESP_LOGW(TAG, "Command 0x%02X rejected: Bluetooth not ready", cmd);
    return;
  }

  this->cmd_ = cmd;
  this->duration_ms_ = duration_ms;
  this->raw_adv_[CMD_INDEX] = cmd;

  if (this->has_tx_power_) {
    esp_err_t err = esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, this->tx_power_);
    if (err != ESP_OK) {
      ESP_LOGE(TAG, "TX power request failed: %s", esp_err_to_name(err));
      return;
    }
    ESP_LOGI(TAG, "Advertising TX power requested index=%d", (int) this->tx_power_);
  }
  ESP_LOGI(TAG, "Command 0x%02X: configuring raw data, duration=%u ms, TX power index=%d",
           cmd, (unsigned) duration_ms, (int) esp_ble_tx_power_get(ESP_BLE_PWR_TYPE_ADV));

  this->state_ = State::CONFIGURING;
  esp_err_t err = esp_ble_gap_config_adv_data_raw(this->raw_adv_, sizeof(this->raw_adv_));
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Raw data request failed: %s", esp_err_to_name(err));
    this->reset_();
    return;
  }
  this->arm_event_timeout_(State::CONFIGURING, "Raw data confirmation timeout");
}

void DimplexOptimyst::start_advertising_() {
  this->state_ = State::STARTING;
  esp_err_t err = esp_ble_gap_start_advertising(&this->params_);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Advertising start request failed: %s", esp_err_to_name(err));
    this->reset_();
    return;
  }
  this->arm_event_timeout_(State::STARTING, "Advertising start confirmation timeout");
}

void DimplexOptimyst::stop_advertising_() {
  this->state_ = State::STOPPING;
  esp_err_t err = esp_ble_gap_stop_advertising();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Advertising stop request failed: %s", esp_err_to_name(err));
    this->fault_("Advertising stop request failed");
    return;
  }
  this->arm_event_timeout_(State::STOPPING, "Advertising stop confirmation timeout");
}

void DimplexOptimyst::gap_event_handler(esp_gap_ble_cb_event_t event,
                                        esp_ble_gap_cb_param_t *param) {
  if (param == nullptr)
    return;
  switch (event) {
    case ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT:
      if (this->state_ != State::CONFIGURING)
        return;
      this->cancel_timeout("dimplex_event");
      if (param->adv_data_raw_cmpl.status != ESP_BT_STATUS_SUCCESS) {
        ESP_LOGE(TAG, "Raw advertising data rejected: status=%d",
                 (int) param->adv_data_raw_cmpl.status);
        this->reset_();
        return;
      }
      ESP_LOGI(TAG, "Raw advertising data configured successfully");
      this->start_advertising_();
      break;

    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
      if (this->state_ != State::STARTING)
        return;
      this->cancel_timeout("dimplex_event");
      if (param->adv_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
        ESP_LOGE(TAG, "Advertising start rejected: status=%d",
                 (int) param->adv_start_cmpl.status);
        this->reset_();
        return;
      }
      this->state_ = State::ADVERTISING;
      ESP_LOGI(TAG, "Advertising START confirmed: cmd=0x%02X, duration=%u ms, TX power index=%d",
               this->cmd_, (unsigned) this->duration_ms_,
               (int) esp_ble_tx_power_get(ESP_BLE_PWR_TYPE_ADV));
      this->set_timeout("dimplex_stop", this->duration_ms_, [this]() {
        if (this->state_ == State::ADVERTISING)
          this->stop_advertising_();
      });
      break;

    case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT:
      if (this->state_ != State::STOPPING)
        return;
      this->cancel_timeout("dimplex_event");
      if (param->adv_stop_cmpl.status != ESP_BT_STATUS_SUCCESS) {
        ESP_LOGE(TAG, "Advertising stop rejected: status=%d",
                 (int) param->adv_stop_cmpl.status);
        this->fault_("Advertising stop rejected");
        return;
      }
      ESP_LOGI(TAG, "Advertising STOP confirmed: cmd=0x%02X", this->cmd_);
      this->reset_();
      break;

    default:
      // Ignore unrelated scanning and connection events from the shared BLE stack.
      break;
  }
}

}  // namespace dimplex_optimyst
}  // namespace esphome

#endif  // USE_ESP32
