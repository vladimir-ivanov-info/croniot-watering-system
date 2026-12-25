#include <gtest/gtest.h>

#include "Tasks/WaterActuator.h"
#include "fakes/FakeWaterGpioDriver.h"

// TaskWaterPlants and TaskWaterPumpSwitch share the pump (GPIO4) and the
// valve. They used to drive the pump pin independently, so the switch could
// start the pump with the valve closed, or stop it in the middle of a
// watering. These tests pin down that both now go through WaterActuator and
// that neither of those can happen.

using Owner = WaterActuator::Owner;

namespace {
constexpr int kPumpOn = WaterSequenceController::kPumpOnLevel;
constexpr int kPumpOff = WaterSequenceController::kPumpOffLevel;
}

TEST(WaterActuator, PumpDoesNotStartWithTheValveClosed) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Manual));

    EXPECT_FALSE(actuator.startPump(Owner::Manual));
    EXPECT_EQ(fake.pumpLevel, kPumpOff);
    EXPECT_FALSE(actuator.pumpRunning());
}

TEST(WaterActuator, PumpStartsOnceTheOwnerHasOpenedTheValve) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Manual));

    ASSERT_TRUE(actuator.openValve(Owner::Manual));
    EXPECT_TRUE(actuator.startPump(Owner::Manual));
    EXPECT_EQ(fake.pumpLevel, kPumpOn);
    EXPECT_EQ(fake.valve1Level, 1);
}

TEST(WaterActuator, ManualOnIsRefusedDuringAWatering) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Watering));

    EXPECT_FALSE(actuator.tryAcquire(Owner::Manual));
    EXPECT_EQ(actuator.owner(), Owner::Watering);
}

TEST(WaterActuator, SwitchCannotStopThePumpMidWatering) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Watering));
    ASSERT_TRUE(actuator.openValve(Owner::Watering));
    ASSERT_TRUE(actuator.startPump(Owner::Watering));

    // What a manual "off" could do, if it tried to drive the pins.
    EXPECT_FALSE(actuator.stopPump(Owner::Manual));
    EXPECT_FALSE(actuator.closeValve(Owner::Manual));
    EXPECT_FALSE(actuator.releaseValve(Owner::Manual));
    actuator.release(Owner::Manual);

    EXPECT_EQ(fake.pumpLevel, kPumpOn);
    EXPECT_EQ(fake.valve1Level, 1);
    EXPECT_EQ(actuator.owner(), Owner::Watering);
}

TEST(WaterActuator, WateringIsRefusedWhileThePumpIsOnByHand) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Manual));
    ASSERT_TRUE(actuator.openValve(Owner::Manual));
    ASSERT_TRUE(actuator.startPump(Owner::Manual));

    EXPECT_FALSE(actuator.tryAcquire(Owner::Watering));
    EXPECT_FALSE(actuator.stopPump(Owner::Watering));
    EXPECT_EQ(fake.pumpLevel, kPumpOn);
}

TEST(WaterActuator, OwnershipIsFreeAgainAfterRelease) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Manual));
    actuator.release(Owner::Manual);

    EXPECT_EQ(actuator.owner(), Owner::None);
    EXPECT_TRUE(actuator.tryAcquire(Owner::Watering));
}

TEST(WaterActuator, ClosingTheValveStopsThePumpFirst) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Manual));
    ASSERT_TRUE(actuator.openValve(Owner::Manual));
    ASSERT_TRUE(actuator.startPump(Owner::Manual));
    fake.calls.clear();

    ASSERT_TRUE(actuator.closeValve(Owner::Manual));

    using Call = FakeWaterGpioDriver::Call;
    std::vector<Call> expected = {{"pump", kPumpOff}, {"valve2", 1}, {"valve1", 0}};
    EXPECT_EQ(fake.calls, expected);
    EXPECT_FALSE(actuator.pumpRunning());
    EXPECT_FALSE(actuator.valveOpen());
}

TEST(WaterActuator, ReleasingWithThePumpRunningStopsIt) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();
    ASSERT_TRUE(actuator.tryAcquire(Owner::Manual));
    ASSERT_TRUE(actuator.openValve(Owner::Manual));
    ASSERT_TRUE(actuator.startPump(Owner::Manual));

    actuator.release(Owner::Manual);

    EXPECT_EQ(fake.pumpLevel, kPumpOff);
    EXPECT_FALSE(actuator.pumpRunning());
}

TEST(WaterActuator, NoneCanNeitherAcquireNorDrive) {
    FakeWaterGpioDriver fake;
    WaterActuator actuator(fake);
    actuator.driveToSafeState();

    EXPECT_FALSE(actuator.tryAcquire(Owner::None));
    EXPECT_FALSE(actuator.openValve(Owner::None));
    EXPECT_FALSE(actuator.startPump(Owner::None));
}

TEST(WaterTiming, ManualOnRemainingCountsDownToZero) {
    constexpr uint32_t limit = WaterTiming::kManualPumpMaxOnMillis;
    EXPECT_EQ(WaterTiming::manualOnRemainingMillis(1000, 1000), limit);
    EXPECT_EQ(WaterTiming::manualOnRemainingMillis(1000 + limit - 1, 1000), 1u);
    EXPECT_EQ(WaterTiming::manualOnRemainingMillis(1000 + limit, 1000), 0u);
    EXPECT_EQ(WaterTiming::manualOnRemainingMillis(1000 + limit + 5000, 1000), 0u);
}

TEST(WaterTiming, ManualOnRemainingSurvivesCounterWraparound) {
    const uint32_t started = 0xFFFFFFFFu - 999u;  // 1 s before the wrap
    const uint32_t now = 4000u;                   // 5 s after `started`
    EXPECT_EQ(WaterTiming::manualOnRemainingMillis(now, started, 60000u), 55000u);
}

TEST(WaterTiming, ManualOnLimitIsBetweenTenAndFifteenMinutes) {
    EXPECT_GE(WaterTiming::kManualPumpMaxOnMillis, 10u * 60u * 1000u);
    EXPECT_LE(WaterTiming::kManualPumpMaxOnMillis, 15u * 60u * 1000u);
}
