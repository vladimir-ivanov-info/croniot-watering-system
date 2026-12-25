#include "Tasks/WaterActuator.h"

void WaterActuator::driveToSafeState() {
    std::lock_guard<std::mutex> lock(mutex_);
    sequence_.driveToSafeState();
    pumpRunning_ = false;
    valveOpen_ = false;
}

bool WaterActuator::tryAcquire(Owner who) {
    if (who == Owner::None) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if (owner_ != Owner::None && owner_ != who) return false;
    owner_ = who;
    return true;
}

void WaterActuator::release(Owner who) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isOwnerLocked(who)) return;
    if (pumpRunning_) {
        sequence_.stopWatering();
        pumpRunning_ = false;
    }
    owner_ = Owner::None;
}

WaterActuator::Owner WaterActuator::owner() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return owner_;
}

bool WaterActuator::pumpRunning() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pumpRunning_;
}

bool WaterActuator::valveOpen() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return valveOpen_;
}

bool WaterActuator::openValve(Owner who) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isOwnerLocked(who)) return false;
    sequence_.openWaterValve();
    valveOpen_ = true;
    return true;
}

bool WaterActuator::closeValve(Owner who) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isOwnerLocked(who)) return false;
    if (pumpRunning_) {
        sequence_.stopWatering();
        pumpRunning_ = false;
    }
    sequence_.closeWaterValve();
    valveOpen_ = false;
    return true;
}

bool WaterActuator::releaseValve(Owner who) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isOwnerLocked(who)) return false;
    sequence_.releaseValve();
    return true;
}

bool WaterActuator::startPump(Owner who) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isOwnerLocked(who) || !valveOpen_) return false;
    sequence_.startWatering();
    pumpRunning_ = true;
    return true;
}

bool WaterActuator::stopPump(Owner who) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isOwnerLocked(who)) return false;
    sequence_.stopWatering();
    pumpRunning_ = false;
    return true;
}
