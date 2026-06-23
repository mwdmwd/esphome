#pragma once

#include "esphome/core/defines.h"

#ifdef USE_MQTT
#ifdef USE_WATER_HEATER

#include "esphome/components/water_heater/water_heater.h"
#include "mqtt_component.h"

namespace esphome::mqtt {

class MQTTWaterHeaterComponent : public mqtt::MQTTComponent {
 public:
  MQTTWaterHeaterComponent(water_heater::WaterHeater *device);
  void send_discovery(JsonObject root, mqtt::SendDiscoveryConfig &config) override;
  bool send_initial_state() override;
  const char *component_type() const override;
  void setup() override;

  MQTT_COMPONENT_CUSTOM_TOPIC(current_temperature, state)
  MQTT_COMPONENT_CUSTOM_TOPIC(mode, state)
  MQTT_COMPONENT_CUSTOM_TOPIC(mode, command)
  MQTT_COMPONENT_CUSTOM_TOPIC(power, command)
  MQTT_COMPONENT_CUSTOM_TOPIC(target_temperature, state)
  MQTT_COMPONENT_CUSTOM_TOPIC(target_temperature, command)

 protected:
  const EntityBase *get_entity() const override;

  bool publish_state_();

  water_heater::WaterHeater *device_;
};

}  // namespace esphome::mqtt

#endif
#endif  // USE_MQTT
