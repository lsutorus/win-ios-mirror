#pragma once

#include "input/HidReport.h"

#include <functional>
#include <string>

namespace input {

using StatusCallback = std::function<void(bool connected, const std::string &status)>;

// Transport-agnostic HID injection interface (no Qt dependency).
class IInputInjector {
public:
    virtual ~IInputInjector() = default;

    virtual bool start() = 0;
    virtual void stop() = 0;

    virtual bool isConnected() const = 0;
    virtual std::string statusText() const = 0;

    virtual void setSettings(const InputSettings &settings) = 0;
    virtual InputSettings settings() const = 0;

    virtual void setStatusCallback(StatusCallback cb) = 0;

    // Raw pointer delta / wheel / button update (implementations may coalesce deltas at ~60-100 Hz
    // while dispatching button press/release edges immediately).
    virtual void queueMouseInput(double dx, double dy, double wheel, uint8_t buttons) = 0;

    // Immediate report injection helpers.
    virtual void sendMouseReport(const MouseReport &report) = 0;
    virtual void sendKeyboardReport(const KeyboardReport &report) = 0;
    virtual void sendConsumerReport(const ConsumerReport &report) = 0;
};

} // namespace input
