#include "TaskWaterPlants.h"
#include "Tasks/TaskWaterPlantsLogic.h"
#include "Tasks/WaterHardware.h"
#include "Tasks/TaskStep.h"
#include "log/Log.h"
#include <memory>
#include <string>

static const char* TAG = "TaskWaterPlants";

TaskWaterPlants::TaskWaterPlants()
    : TaskBase("TaskWaterPlants", 4096, 1, 1) {
    // Configures the pump and valve pins and leaves them in the safe state.
    waterActuator();
}

void TaskWaterPlants::loop() {
    SimpleTaskData* raw = nullptr;
    if (xQueueReceive(messageQueue, &raw, portMAX_DELAY) == pdPASS && raw) {
        std::unique_ptr<SimpleTaskData> taskData(raw);
        executeTask(*taskData);
    }
    ESP_LOGI(TAG, "Loop finished");
}

void TaskWaterPlants::run() {
    TaskController::instance().registerCallback(std::string(DEVICE_UUID), getUid(), this);
}

void TaskWaterPlants::executeTask(SimpleTaskData& taskData) {
    TaskProgressUpdate startProgress(getUid(), taskData.taskUid, "RUNNING", 0.0f, "");
    TaskController::instance().enqueueTaskProgressUpdate(startProgress);

    ESP_LOGI(TAG, "Running watering task");
    int parameterDuration = static_cast<int>(TASK_WATER_PLANTS_PARAMETER_DURATION);

    auto it = taskData.parametersValues.find(parameterDuration);
    if (it == taskData.parametersValues.end()) {
        ESP_LOGE(TAG, "Key not found: %d", parameterDuration);
        // Template for other projects: a structured event alongside the
        // plain log line, for the cases worth finding without grepping
        // through free-text messages. Doesn't fix the bug this reveals
        // (no FAILED progress update follows - see the plan's PR8 notes);
        // that's a separate, deliberate fix left for its own change.
        croniot::log::event("task_param_missing", croniot::log::Level::Error,
                            {{"taskUid", std::to_string(taskData.taskUid)},
                             {"param", std::to_string(parameterDuration)}});
        return;
    }

    auto parsedSeconds = TaskWaterPlantsLogic::parseDurationSeconds(it->second);
    if (!parsedSeconds.has_value()) {
        ESP_LOGE(TAG, "Invalid duration value: %s", it->second.c_str());
        return;
    }

    int durationSeconds = TaskWaterPlantsLogic::clampDurationSeconds(*parsedSeconds);
    int wateringDurationMillis = durationSeconds * 1000;
    int totalDuration = TaskWaterPlantsLogic::computeTotalDurationMillis(wateringDurationMillis);
    int elapsed = 0;

    // The pump and the valve are shared with TaskWaterPumpSwitch. If the
    // pump is on by hand, this watering is refused rather than queued or
    // taking over: the switch's "off" is the user's call, not ours.
    WaterActuator& actuator = waterActuator();
    constexpr WaterActuator::Owner kOwner = WaterActuator::Owner::Watering;
    if (!actuator.tryAcquire(kOwner)) {
        ESP_LOGW(TAG, "Water pump in manual use: watering %d refused", taskData.taskUid);
        TaskProgressUpdate refused(getUid(), taskData.taskUid, "ERROR", 0.0f,
                                   "Water pump is on by hand: turn the water pump switch off and try again");
        TaskController::instance().enqueueTaskProgressUpdate(refused);
        return;
    }

    auto sendProgress = [&](int elapsedMillis) {
        float progress = TaskWaterPlantsLogic::computeProgress(elapsedMillis, totalDuration);
        TaskProgressUpdate prog(getUid(), taskData.taskUid, "RUNNING", progress, "");
        TaskController::instance().enqueueTaskProgressUpdate(prog);
    };

    // Plan §7.6: an auditable record of each step - "¿se cerró la
    // válvula?" - independent of the progress-percentage updates above,
    // which report *how far along* the task is, not whether each
    // physical action actually happened. `ok=true` here reflects that
    // the call was made, not a sensor confirmation the valve actually
    // moved - this hardware has no position feedback to check against.
    actuator.openValve(kOwner);
    croniot::task::step(taskData.taskUid, "valve_open", true);
    for (int i = 0; i < TaskWaterPlantsLogic::kOpenTimeMillis; i += 1000) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        elapsed += 1000;
        sendProgress(elapsed);
    }

    actuator.startPump(kOwner);
    croniot::task::step(taskData.taskUid, "watering_start", true);
    for (int i = 0; i < wateringDurationMillis; i += 1000) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        elapsed += 1000;
        sendProgress(elapsed);
    }

    actuator.stopPump(kOwner);
    croniot::task::step(taskData.taskUid, "watering_stop", true);
    for (int i = 0; i < TaskWaterPlantsLogic::kCloseDelayMillis; i += 1000) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        elapsed += 1000;
        sendProgress(elapsed);
    }

    actuator.closeValve(kOwner);
    croniot::task::step(taskData.taskUid, "valve_close", true);
    for (int i = 0; i < TaskWaterPlantsLogic::kCloseTimeMillis; i += 1000) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        elapsed += 1000;
        float progress = TaskWaterPlantsLogic::computeProgress(elapsed, totalDuration);

        TaskProgressUpdate prog;
        if (progress < 100.0f) {
            prog = TaskProgressUpdate(getUid(), taskData.taskUid, "RUNNING", progress, "");
        } else {
            prog = TaskProgressUpdate(getUid(), taskData.taskUid, "COMPLETED", 100.0f, "");
        }
        TaskController::instance().enqueueTaskProgressUpdate(prog);
    }

    // The valve has had its closing time: stop driving it, so both lines are
    // back to the resting state (otherwise valve2 stays high until reboot and
    // wateringIdle() in main.cpp keeps refusing firmware updates).
    actuator.releaseValve(kOwner);
    actuator.release(kOwner);

    ESP_LOGI(TAG, "Watering task finished");
}
