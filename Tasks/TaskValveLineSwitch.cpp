#include "TaskValveLineSwitch.h"

#include <memory>

#include "Tasks/TaskProgressUpdate.h"
#include "Tasks/TaskController.h"
#include "secrets.h"

TaskValveLineSwitch::TaskValveLineSwitch(int taskUid, const char* name, gpio_num_t pin)
    : TaskBase(name, 4096, 1, 1), taskUid_(taskUid), name_(name), pin_(pin) {
    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_DISABLE;
    // INPUT_OUTPUT, not OUTPUT: lets main.cpp's OTA gate read back the level
    // (an output-only pin always reads 0).
    io_conf.mode = GPIO_MODE_INPUT_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << pin_);
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    gpio_config(&io_conf);

    gpio_set_level(pin_, kLineIdleLevel);
}

void TaskValveLineSwitch::loop() {
    SimpleTaskData* raw = nullptr;
    if (xQueueReceive(messageQueue, &raw, portMAX_DELAY) == pdPASS && raw) {
        std::unique_ptr<SimpleTaskData> taskData(raw);
        executeTask(*taskData);
    }
}

void TaskValveLineSwitch::run() {
    // TaskController answers a state-sync request with getCurrentState(); if it
    // stays empty the app receives "" and cannot draw the switch.
    currentState = "off";
    TaskProgressUpdate update(getUid(), -1, "off", -1.0f, "");
    TaskController::instance().enqueueTaskProgressUpdate(update);

    TaskController::instance().registerCallback(std::string(DEVICE_UUID), getUid(), this);
}

void TaskValveLineSwitch::executeTask(SimpleTaskData& taskData) {
    auto it = taskData.parametersValues.find(kSwitchStateParameterUid);
    if (it == taskData.parametersValues.end()) {
        ESP_LOGW(name_, "Missing switch state parameter");
        return;
    }
    const std::string& state = it->second;

    if (state == "on") {
        gpio_set_level(pin_, kLineActiveLevel);
        currentState = "on";
    } else if (state == "off") {
        gpio_set_level(pin_, kLineIdleLevel);
        currentState = "off";
    } else {
        ESP_LOGW(name_, "Unknown state: %s", state.c_str());
        return;
    }

    ESP_LOGI(name_, "GPIO%d -> %s", static_cast<int>(pin_), state.c_str());
    TaskProgressUpdate update(getUid(), taskData.taskUid, state, 0.0, "");
    TaskController::instance().enqueueTaskProgressUpdate(update);
}
