#ifndef ADS1115CONTROLLER_H
#define ADS1115CONTROLLER_H

#include "ads1x15.hpp"
#include "i2c.hpp"

#include <atomic>
#include <memory>

class ADS1115Controller {
public:
    ADS1115Controller();
    ~ADS1115Controller();

    static ADS1115Controller& instance() {
        static ADS1115Controller _instance;
        return _instance;
    }

    int readValueBlocking(int pin);

    // While paused, reads return -1 without touching the I2C bus. Set during
    // an OTA download (main.cpp): the I2C interrupt is off while the flash
    // is erased or written, so every read times out, and both recorded
    // watchdog hangs had an I2C read failing in the middle of a flash erase
    // (documentation/PENDIENTES.md).
    void setPaused(bool paused) { paused_.store(paused); }

private:
    std::unique_ptr<espp::I2c> i2c;
    std::unique_ptr<espp::Ads1x15> ads;
    std::atomic<bool> paused_{false};
};

#endif
