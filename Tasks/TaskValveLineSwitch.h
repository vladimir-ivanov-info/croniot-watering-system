#ifndef TASKVALVELINESWITCH_H
#define TASKVALVELINESWITCH_H

#include <string>

#include "driver/gpio.h"
#include "esp_log.h"

#include "Tasks/TaskBase.h"
#include "Tasks/SimpleTaskData.h"

// Test switch for ONE of the two lines that go from the board to the valve
// controller (GPIO5 / GPIO18). Two instances are registered, one per line,
// so the app shows two independent "switch" task types.
//
// The two instances are independent: nothing here stops both lines from being
// high at the same time. WaterSequenceController never does that (open =
// 1/0, close = 0/1, idle = 0/0), so what the controller does with 1/1 is
// unknown - use this task for bench tests only.
class TaskValveLineSwitch : public TaskBase {

public:
    // taskUid: task type uid declared to the server. pin: GPIO of the line.
    TaskValveLineSwitch(int taskUid, const char* name, gpio_num_t pin);
    int getUid() override { return taskUid_; }

    void loop() override;
    void run() override;

    // The only parameter of the task type, the on/off switch.
    static constexpr int kSwitchStateParameterUid = 1;

    // Level that leaves the line idle (main.cpp's OTA gate expects it).
    static constexpr int kLineIdleLevel = 0;
    static constexpr int kLineActiveLevel = 1;

private:
    int taskUid_;
    const char* name_;
    gpio_num_t pin_;

    void executeTask(SimpleTaskData& taskData) override;
};

#endif
