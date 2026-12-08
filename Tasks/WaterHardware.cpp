#include "Tasks/WaterHardware.h"

#include "driver/gpio.h"

#include "Tasks/Esp32WaterGpioDriver.h"
#include "Tasks/TaskWaterPlants.h"

namespace {

WaterActuator& createWaterActuator() {
    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_DISABLE;
    // INPUT_OUTPUT, not OUTPUT: lets main.cpp's OTA gate read back whether
    // a relay is on (an output-only pin always reads 0).
    io_conf.mode = GPIO_MODE_INPUT_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << TaskWaterPlants::pinWaterPump) |
                           (1ULL << TaskWaterPlants::pinElectricValve1) |
                           (1ULL << TaskWaterPlants::pinElectricValve2);
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    gpio_config(&io_conf);

    static Esp32WaterGpioDriver driver(TaskWaterPlants::pinWaterPump,
                                       TaskWaterPlants::pinElectricValve1,
                                       TaskWaterPlants::pinElectricValve2);
    static WaterActuator actuator(driver);
    actuator.driveToSafeState();
    return actuator;
}

} // namespace

WaterActuator& waterActuator() {
    static WaterActuator& instance = createWaterActuator();
    return instance;
}
