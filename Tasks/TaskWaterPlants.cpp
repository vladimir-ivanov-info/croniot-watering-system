#include "TaskWaterPlants.h"
#include "Tasks/TaskWaterPlantsLogic.h"
#include "Tasks/TaskStep.h"
#include "log/Log.h"
#include <memory>
#include <string>

static const char* TAG = "TaskWaterPlants";

TaskWaterPlants::TaskWaterPlants()
    : TaskBase("TaskWaterPlants", 4096, 1, 1),
      gpioDriver_(pinWaterPump, pinElectricValve1, pinElectricValve2),
      sequence_(gpioDriver_) {
    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_DISABLE;
    // INPUT_OUTPUT, not OUTPUT: lets main.cpp's OTA gate read back whether
    // a relay is on (an output-only pin always reads 0).
    io_conf.mode = GPIO_MODE_INPUT_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << pinWaterPump) | (1ULL << pinElectricValve1) | (1ULL << pinElectricValve2);
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    gpio_config(&io_conf);

    sequence_.driveToSafeState();
}

void TaskWaterPlants::loop() {
    SimpleTaskData* raw = nullptr;
    if (xQueueReceive(messageQueue, &raw, portMAX_DELAY) == pdPASS && raw) {
        std::unique_ptr<SimpleTaskData> taskData(raw);
        runTask(*taskData);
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
        // through free-text messages. The ERROR update below ends the task
        // (it already reported RUNNING), so it doesn't stay RUNNING forever.
        croniot::log::event("task_param_missing", croniot::log::Level::Error,
                            {{"taskUid", std::to_string(taskData.taskUid)},
                             {"param", std::to_string(parameterDuration)}});
        TaskProgressUpdate error(getUid(), taskData.taskUid, "ERROR", 0.0f,
                                 "Missing parameter: duration (" + std::to_string(parameterDuration) + ")");
        TaskController::instance().enqueueTaskProgressUpdate(error);
        return;
    }

    auto parsedSeconds = TaskWaterPlantsLogic::parseDurationSeconds(it->second);
    if (!parsedSeconds.has_value()) {
        ESP_LOGE(TAG, "Invalid duration value: %s", it->second.c_str());
        TaskProgressUpdate error(getUid(), taskData.taskUid, "ERROR", 0.0f,
                                 "Invalid duration: '" + it->second.substr(0, 32) + "'");
        TaskController::instance().enqueueTaskProgressUpdate(error);
        return;
    }

    int durationSeconds = TaskWaterPlantsLogic::clampDurationSeconds(*parsedSeconds);
    int wateringDurationMillis = durationSeconds * 1000;
    int totalDuration = TaskWaterPlantsLogic::computeTotalDurationMillis(wateringDurationMillis);
    int elapsed = 0;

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
    sequence_.openWaterValve();
    croniot::task::step(taskData.taskUid, "valve_open", true);
    for (int i = 0; i < TaskWaterPlantsLogic::kOpenTimeMillis; i += 1000) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        elapsed += 1000;
        sendProgress(elapsed);
    }

    sequence_.startWatering();
    croniot::task::step(taskData.taskUid, "watering_start", true);
    for (int i = 0; i < wateringDurationMillis; i += 1000) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        elapsed += 1000;
        sendProgress(elapsed);
    }

    sequence_.stopWatering();
    croniot::task::step(taskData.taskUid, "watering_stop", true);
    for (int i = 0; i < TaskWaterPlantsLogic::kCloseDelayMillis; i += 1000) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        elapsed += 1000;
        sendProgress(elapsed);
    }

    sequence_.closeWaterValve();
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
    sequence_.releaseValve();

    ESP_LOGI(TAG, "Watering task finished");
}
