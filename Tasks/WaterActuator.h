#ifndef WATERACTUATOR_H
#define WATERACTUATOR_H

#include <cstdint>
#include <mutex>

#include "Tasks/IWaterGpioDriver.h"
#include "Tasks/WaterSequenceController.h"

// Single owner of the water pump relay (GPIO4) and the motorized valve.
//
// TaskWaterPlants (timed watering) and TaskWaterPumpSwitch (manual switch)
// run on different FreeRTOS tasks. Both used to drive the pump pin on their
// own, so the switch could stop the pump in the middle of a watering, or
// start it with the valve closed. Now every pin change goes through here:
//
// - One user at a time: a task calls tryAcquire() before touching anything
//   and release() at the end. While one holds it, the other is refused
//   (tryAcquire() returns false) and must report that, instead of waiting
//   or taking over.
// - Every operation checks that the caller is the current owner; otherwise
//   it does nothing and returns false.
// - The pump only starts after the owner has opened the valve
//   (startPump() refuses otherwise): the pump pushes water through the
//   valve, so running it with the valve closed would run it against a
//   closed outlet. Closing the valve stops the pump first.
//
// "Valve open" means the open command was given: this hardware has no
// position feedback. The caller still waits TaskWaterPlantsLogic::kOpenTimeMillis
// before starting the pump, like the watering sequence always did.
//
// Pure C++ (std::mutex, no ESP-IDF headers) so it runs in the host tests.
class WaterActuator {
public:
    enum class Owner { None, Watering, Manual };

    explicit WaterActuator(IWaterGpioDriver& driver) : sequence_(driver) {}

    // Pump off, valve closed and then released. Boot only: ignores ownership.
    void driveToSafeState();

    // Takes exclusive use for `who`. False if another owner holds it.
    // Taking it again by the same owner succeeds (no-op).
    bool tryAcquire(Owner who);

    // Gives it back. Does not touch the pins: the owner must have left the
    // pump off and the valve released. If it did not, the pump is stopped.
    void release(Owner who);

    Owner owner() const;
    bool pumpRunning() const;
    bool valveOpen() const;

    bool openValve(Owner who);
    // Stops the pump first if it is still running.
    bool closeValve(Owner who);
    bool releaseValve(Owner who);
    // Refused (false) unless `who` owns it and opened the valve.
    bool startPump(Owner who);
    bool stopPump(Owner who);

private:
    bool isOwnerLocked(Owner who) const { return who != Owner::None && owner_ == who; }

    mutable std::mutex mutex_;
    WaterSequenceController sequence_;
    Owner owner_ = Owner::None;
    bool valveOpen_ = false;
    bool pumpRunning_ = false;
};

// The valve timings (open, pump stop to close, close) are the watering
// sequence's, in TaskWaterPlantsLogic; the manual switch uses the same ones.
namespace WaterTiming {

// A manual "on" turns itself off after this long. The switch has no other
// limit: without it, a lost "off" (connection gone, app closed) would leave
// the pump running until someone notices.
constexpr uint32_t kManualPumpMaxOnMillis = 10u * 60u * 1000u;

// Milliseconds left before a manual "on" that started at `startedMillis`
// must be switched off, 0 if already due. Unsigned arithmetic, so it stays
// right when the millisecond counter wraps around.
constexpr uint32_t manualOnRemainingMillis(uint32_t nowMillis, uint32_t startedMillis,
                                           uint32_t limitMillis = kManualPumpMaxOnMillis) {
    uint32_t elapsed = nowMillis - startedMillis;
    return elapsed >= limitMillis ? 0u : limitMillis - elapsed;
}

} // namespace WaterTiming

#endif
