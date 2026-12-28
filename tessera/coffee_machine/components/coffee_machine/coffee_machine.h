#pragma once
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"
#include <string>

namespace esphome::coffee_machine {

// What a tile was set up with, which the card opened from it needs as well.
struct Setup {
  tessera::Text status, wake, power, name;
  bool ask = true;
};

// The plugin: a tile of a coffee machine from the Coffee Machine integration (github.com/timothy-gibson/ha-coffee-machine)
// and the card a tap on it opens. It keeps no state of its own: the integration works out what the machine is doing.
class CoffeeMachine : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
  void open(const Setup &setup, int tile);

 protected:
  Setup opening_;   // of the tile whose card is being opened
};

}  // namespace esphome::coffee_machine
