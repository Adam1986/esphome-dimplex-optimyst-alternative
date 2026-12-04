#pragma once

#include "esphome/core/component.h"

#ifdef USE_ESP32
#include <esp_bt.h>
#include <esp_gap_ble_api.h>

namespace esphome {
namespace dimplex_optimyst {

class DimplexOptimyst : public Component {
 public:
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override;

  void set_min_interval(uint32_t ms) { this->min_interval_ = ms; }
  void set_max_interval(uint32_t ms) { this->max_interval_ = ms; }
  void set_tx_power(esp_power_level_t power) {
    this->tx_power_ = power;
    this->has_tx_power_ = true;
  }

  // Called by ESPHome on its main loop, not from the Bluetooth task.
  void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param);
  void ble_before_disabled_event_handler();

  // Non-blocking. Duration begins only after successful start confirmation.
  // Commands arriving while another command is in progress are rejected.
  void send_command(uint8_t cmd, uint32_t duration_ms);

 protected:
  enum class State : uint8_t { IDLE, CONFIGURING, STARTING, ADVERTISING, STOPPING, FAULT };
  void start_advertising_();
  void stop_advertising_();
  void reset_();
  void arm_event_timeout_(State expected, const char *stage);
  void fault_(const char *stage);

  uint8_t raw_adv_[15]{};
  esp_ble_adv_params_t params_{};
  State state_{State::IDLE};
  uint8_t cmd_{0};
  uint32_t duration_ms_{0};
  uint32_t min_interval_{20};
  uint32_t max_interval_{40};
  esp_power_level_t tx_power_{ESP_PWR_LVL_P3};
  bool has_tx_power_{false};
};

}  // namespace dimplex_optimyst
}  // namespace esphome

#endif  // USE_ESP32
