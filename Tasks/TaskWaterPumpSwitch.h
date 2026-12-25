#ifndef TASKWATERPUMPSWITCH_H
#define TASKWATERPUMPSWITCH_H

#include <map>
#include <string>

#include "esp_log.h"

#include "Tasks/TaskBase.h"
#include "Tasks/TaskData.h"
#include "Tasks/SimpleTaskData.h"
#include "Tasks/TaskProgressUpdate.h"
#include "Tasks/TaskController.h"

#include "Sensors/SensorDefs.h"
#include "secrets.h"

// Manual switch for the water pump. It shares the pump and the valve with
// TaskWaterPlants through WaterActuator (Tasks/WaterHardware.h):
// - "on" opens the valve, waits for it, then starts the pump. Refused while
//   a watering is running (reply: "off" plus an error message).
// - "off" stops the pump and closes the valve. It only undoes a manual "on":
//   it does not stop a watering in progress.
// - A manual "on" switches itself off after
//   WaterTiming::kManualPumpMaxOnMillis, and reports "off" like any other
//   state change.
class TaskWaterPumpSwitch : public TaskBase {

public:
    TaskWaterPumpSwitch();
    int getUid() override { return TASK_WATER_PUMP_SWITCH; }

    void loop() override;
    void run() override;

private:
    std::map<int, std::string> parametersValues;

    bool manualOn_ = false;
    uint32_t manualOnSinceMillis_ = 0;
    // taskUid of the order that switched the pump on: the automatic "off"
    // is reported under it, so that order's history shows on -> off.
    int manualOnTaskUid_ = -1;

    struct TaskParams {
        TaskWaterPumpSwitch* obj;
    };

    void executeTask(SimpleTaskData& taskData) override;

    void switchOn(int taskUid);
    void switchOff(int taskUid, const std::string& reason);
    void report(int taskUid, const std::string& state, const std::string& message);
};

#endif
