#include "mqtt_water_heater.h"
#include "esphome/core/log.h"
#include "esphome/core/progmem.h"

#include "mqtt_const.h"

#ifdef USE_MQTT
#ifdef USE_WATER_HEATER

#include <cmath>

namespace esphome::mqtt {

static const char *const TAG = "mqtt.water_heater";

using namespace esphome::water_heater;

// Water heater mode MQTT strings indexed by WaterHeaterMode enum (0-6): OFF, ECO, ELECTRIC, PERFORMANCE, HIGH_DEMAND,
// HEAT_PUMP, GAS
PROGMEM_STRING_TABLE(WaterHeaterMqttModeStrings, "off", "eco", "electric", "performance", "high_demand", "heat_pump",
                     "gas", "unknown");

static ProgmemStr water_heater_mode_to_mqtt_str(WaterHeaterMode mode) {
  return WaterHeaterMqttModeStrings::get_progmem_str(static_cast<uint8_t>(mode),
                                                     WaterHeaterMqttModeStrings::LAST_INDEX);
}

static bool is_valid_ha_precision(float step) { return step == 1.0f || step == 0.5f || step == 0.1f; }

MQTTWaterHeaterComponent::MQTTWaterHeaterComponent(WaterHeater *device) : device_(device) {}

void MQTTWaterHeaterComponent::setup() {
  auto traits = this->device_->get_traits();

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_OPERATION_MODE)) {
    this->subscribe(this->get_mode_command_topic(), [this](const std::string &topic, const std::string &payload) {
      auto call = this->device_->make_call();
      call.set_mode(payload);
      call.perform();
    });
  }

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_TARGET_TEMPERATURE) &&
      !traits.get_supports_two_point_target_temperature()) {
    this->subscribe(this->get_target_temperature_command_topic(),
                    [this](const std::string &topic, const std::string &payload) {
                      auto val = parse_number<float>(payload);
                      if (!val.has_value()) {
                        ESP_LOGW(TAG, "Can't convert '%s' to number!", payload.c_str());
                        return;
                      }
                      auto call = this->device_->make_call();
                      call.set_target_temperature(*val);
                      call.perform();
                    });
  }

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_ON_OFF)) {
    this->subscribe(this->get_power_command_topic(), [this](const std::string &topic, const std::string &payload) {
      switch (parse_on_off(payload.c_str())) {
        case PARSE_ON: {
          auto call = this->device_->make_call();
          call.set_on(true);
          call.perform();
          break;
        }
        case PARSE_OFF: {
          auto call = this->device_->make_call();
          call.set_on(false);
          call.perform();
          break;
        }
        case PARSE_TOGGLE:
        case PARSE_NONE:
        default:
          ESP_LOGW(TAG, "'%s': Received unknown power payload: %s", this->friendly_name_().c_str(), payload.c_str());
          this->status_momentary_warning("state", 5000);
          break;
      }
    });
  }

  this->device_->add_on_state_callback([this](WaterHeater & /*unused*/) { this->publish_state_(); });
}

MQTT_COMPONENT_TYPE(MQTTWaterHeaterComponent, "water_heater")
const EntityBase *MQTTWaterHeaterComponent::get_entity() const { return this->device_; }

void MQTTWaterHeaterComponent::send_discovery(JsonObject root, mqtt::SendDiscoveryConfig &config) {
  auto traits = this->device_->get_traits();

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_CURRENT_TEMPERATURE)) {
    root[MQTT_CURRENT_TEMPERATURE_TOPIC] = this->get_current_temperature_state_topic();
  }

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_OPERATION_MODE)) {
    root[MQTT_MODE_COMMAND_TOPIC] = this->get_mode_command_topic();
    root[MQTT_MODE_STATE_TOPIC] = this->get_mode_state_topic();

    JsonArray modes = root[MQTT_MODES].to<JsonArray>();
    if (traits.supports_mode(WATER_HEATER_MODE_OFF))
      modes.add(ESPHOME_F("off"));
    if (traits.supports_mode(WATER_HEATER_MODE_ECO))
      modes.add(ESPHOME_F("eco"));
    if (traits.supports_mode(WATER_HEATER_MODE_ELECTRIC))
      modes.add(ESPHOME_F("electric"));
    if (traits.supports_mode(WATER_HEATER_MODE_PERFORMANCE))
      modes.add(ESPHOME_F("performance"));
    if (traits.supports_mode(WATER_HEATER_MODE_HIGH_DEMAND))
      modes.add(ESPHOME_F("high_demand"));
    if (traits.supports_mode(WATER_HEATER_MODE_HEAT_PUMP))
      modes.add(ESPHOME_F("heat_pump"));
    if (traits.supports_mode(WATER_HEATER_MODE_GAS))
      modes.add(ESPHOME_F("gas"));
  }

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_TARGET_TEMPERATURE) &&
      !traits.get_supports_two_point_target_temperature()) {
    root[MQTT_TEMPERATURE_COMMAND_TOPIC] = this->get_target_temperature_command_topic();
    root[MQTT_TEMPERATURE_STATE_TOPIC] = this->get_target_temperature_state_topic();
  }

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_ON_OFF)) {
    root[MQTT_POWER_COMMAND_TOPIC] = this->get_power_command_topic();
  }

  if (traits.get_max_temperature() > traits.get_min_temperature()) {
    root[MQTT_MIN_TEMP] = traits.get_min_temperature();
    root[MQTT_MAX_TEMP] = traits.get_max_temperature();
  }
  if (is_valid_ha_precision(traits.get_target_temperature_step())) {
    root[MQTT_CURRENT_TEMPERATURE_STEP] = traits.get_target_temperature_step();
  }
  root[MQTT_TEMPERATURE_UNIT] = "C";

  config.state_topic = false;
  config.command_topic = false;
}

bool MQTTWaterHeaterComponent::send_initial_state() { return this->publish_state_(); }

bool MQTTWaterHeaterComponent::publish_state_() {
  auto traits = this->device_->get_traits();
  char topic_buf[MQTT_DEFAULT_TOPIC_MAX_LEN];
  bool success = true;

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_OPERATION_MODE)) {
    if (!this->publish(this->get_mode_state_topic_to(topic_buf),
                       water_heater_mode_to_mqtt_str(this->device_->get_mode())))
      success = false;
  }

  char payload[VALUE_ACCURACY_MAX_LEN];
  size_t len;
  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_CURRENT_TEMPERATURE) &&
      !std::isnan(this->device_->get_current_temperature())) {
    len = value_accuracy_to_buf(payload, this->device_->get_current_temperature(), 1);
    if (!this->publish(this->get_current_temperature_state_topic_to(topic_buf), payload, len))
      success = false;
  }

  if (traits.has_feature_flags(WATER_HEATER_SUPPORTS_TARGET_TEMPERATURE) &&
      !traits.get_supports_two_point_target_temperature() && !std::isnan(this->device_->get_target_temperature())) {
    len = value_accuracy_to_buf(payload, this->device_->get_target_temperature(), 1);
    if (!this->publish(this->get_target_temperature_state_topic_to(topic_buf), payload, len))
      success = false;
  }

  return success;
}

}  // namespace esphome::mqtt

#endif
#endif  // USE_MQTT
