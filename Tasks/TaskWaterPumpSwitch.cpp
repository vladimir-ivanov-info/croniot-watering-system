#include "TaskWaterPumpSwitch.h"
#include "Tasks/TaskWaterPlantsLogic.h"
#include "Tasks/WaterHardware.h"
#include <memory>

static const char* TAG = "TaskWaterPumpSwitch";

static constexpr WaterActuator::Owner kOwner = WaterActuator::Owner::Manual;

// Wraps around like the tick counter; WaterTiming::manualOnRemainingMillis
// only looks at differences, so that is fine.
static uint32_t nowMillis() {
    return static_cast<uint32_t>(xTaskGetTickCount()) * portTICK_PERIOD_MS;
}

TaskWaterPumpSwitch::TaskWaterPumpSwitch()
    : TaskBase("TaskWaterPumpSwitch", 4096, 1, 1) {
    // Configures the pump and valve pins and leaves them in the safe state.
    waterActuator();
}

void TaskWaterPumpSwitch::loop() {
    TickType_t wait = portMAX_DELAY;
    if (manualOn_) {
        uint32_t remaining = WaterTiming::manualOnRemainingMillis(nowMillis(), manualOnSinceMillis_);
        if (remaining == 0) {
            ESP_LOGW(TAG, "Pump on by hand for %u s: switching it off",
                     (unsigned)(WaterTiming::kManualPumpMaxOnMillis / 1000));
            switchOff(manualOnTaskUid_, "Switched off automatically after " +
                                            std::to_string(WaterTiming::kManualPumpMaxOnMillis / 60000) +
                                            " min on");
            return;
        }
        // +1: wake up just after the deadline, not just before it.
        wait = pdMS_TO_TICKS(remaining) + 1;
    }

    SimpleTaskData* raw = nullptr;
    if (xQueueReceive(messageQueue, &raw, wait) == pdPASS && raw) {
        std::unique_ptr<SimpleTaskData> taskData(raw);
        executeTask(*taskData);
        ESP_LOGI(TAG, "Loop finished");
    }
}

void TaskWaterPumpSwitch::run() {
    // TaskController answers a state-sync request with getCurrentState(); if it
    // stays empty the app receives "" and cannot draw the switch.
    currentState = "off";
    TaskProgressUpdate update(getUid(), -1, "off", -1.0f, "");
    TaskController::instance().enqueueTaskProgressUpdate(update);

    TaskController::instance().registerCallback(std::string(DEVICE_UUID), getUid(), this);
}

void TaskWaterPumpSwitch::executeTask(SimpleTaskData& taskData) {
    ESP_LOGI(TAG, "Running RelaySwitch task");

    // find(), not at(): exceptions are disabled, so at() on a missing key
    // aborts and restarts the board.
    auto it = taskData.parametersValues.find(TASK_RELAY_SWITCH_PARAMETER_SWITCH_STATE);
    if (it == taskData.parametersValues.end()) {
        ESP_LOGE(TAG, "Key not found: %d", (int)TASK_RELAY_SWITCH_PARAMETER_SWITCH_STATE);
        return;
    }
    const std::string& state = it->second;

    if (state == "on") {
        switchOn(taskData.taskUid);
    } else if (state == "off") {
        switchOff(taskData.taskUid, "");
    } else {
        ESP_LOGW(TAG, "Unknown state: %s", state.c_str());
    }

    ESP_LOGI(TAG, "RelaySwitch task finished");
}

void TaskWaterPumpSwitch::switchOn(int taskUid) {
    if (manualOn_) {
        // Already on: the original time limit still applies.
        report(taskUid, "on", "");
        return;
    }

    WaterActuator& actuator = waterActuator();
    if (!actuator.tryAcquire(kOwner)) {
        ESP_LOGW(TAG, "Watering in progress: manual on refused");
        report(taskUid, "off", "Watering in progress: the pump cannot be switched on by hand until it ends");
        return;
    }

    // Same order as a watering: valve first, pump once the valve has had
    // time to open (the pump must not push against a closed valve).
    actuator.openValve(kOwner);
    vTaskDelay(pdMS_TO_TICKS(TaskWaterPlantsLogic::kOpenTimeMillis));
    if (!actuator.startPump(kOwner)) {
        ESP_LOGE(TAG, "Pump refused to start: closing the valve");
        actuator.closeValve(kOwner);
        vTaskDelay(pdMS_TO_TICKS(TaskWaterPlantsLogic::kCloseTimeMillis));
        actuator.releaseValve(kOwner);
        actuator.release(kOwner);
        report(taskUid, "off", "The pump could not be started");
        return;
    }

    manualOn_ = true;
    manualOnSinceMillis_ = nowMillis();
    manualOnTaskUid_ = taskUid;
    report(taskUid, "on", "");
}

void TaskWaterPumpSwitch::switchOff(int taskUid, const std::string& reason) {
    WaterActuator& actuator = waterActuator();
    if (!manualOn_) {
        // Nothing of ours to undo. An "off" does not stop a watering: that
        // would leave TaskWaterPlants' sequence (and its progress) half done.
        bool watering = actuator.owner() == WaterActuator::Owner::Watering;
        report(taskUid, "off", watering ? "Watering in progress: the pump switch does not stop it" : "");
        return;
    }

    actuator.stopPump(kOwner);
    manualOn_ = false;
    manualOnTaskUid_ = -1;
    report(taskUid, "off", reason);

    // The valve stays ours until it is closed and released, so a watering
    // that arrives in these seconds is refused rather than racing it.
    vTaskDelay(pdMS_TO_TICKS(TaskWaterPlantsLogic::kCloseDelayMillis));
    actuator.closeValve(kOwner);
    vTaskDelay(pdMS_TO_TICKS(TaskWaterPlantsLogic::kCloseTimeMillis));
    actuator.releaseValve(kOwner);
    actuator.release(kOwner);
}

void TaskWaterPumpSwitch::report(int taskUid, const std::string& state, const std::string& message) {
    currentState = state;
    TaskProgressUpdate update(getUid(), taskUid, state, 0.0f, message);
    TaskController::instance().enqueueTaskProgressUpdate(update);
}
