#ifndef WATERHARDWARE_H
#define WATERHARDWARE_H

#include "Tasks/WaterActuator.h"

// The board's only WaterActuator, over the real pins (pump GPIO4, valve
// GPIO5/GPIO18; see TaskWaterPlants.h). The first call configures the pins
// and leaves them in the safe state. Every task that drives the pump or the
// valve goes through this object, never through gpio_set_level.
WaterActuator& waterActuator();

#endif
