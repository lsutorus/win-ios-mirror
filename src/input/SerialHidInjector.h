#pragma once

#include "input/IInputInjector.h"

#include <mutex>

namespace input {

// Optional future fallback stub for an ESP32-S3 / RP2040 USB-Serial TinyUSB/BLE HID bridge.
// Not required on Windows 11 systems where WinRtHogpInjector succeeds.
class SerialHidInjector final : public IInputInjector {
public:
    explicit SerialHidInjector(std::string portName = {});

    bool start() override;
    void stop() override;

    bool isConnected() const override;
    std::string statusText() const override;

    void setSettings(const InputSettings &settings) override;
    InputSettings settings() const override;
    void setStatusCallback(StatusCallback cb) override;

    void queueMouseInput(double dx, double dy, double wheel, uint8_t buttons) override;
    void sendMouseReport(const MouseReport &report) override;
    void sendKeyboardReport(const KeyboardReport &report) override;
    void sendConsumerReport(const ConsumerReport &report) override;

private:
    std::string m_portName;
    mutable std::mutex m_mutex;
    InputSettings m_settings{};
    StatusCallback m_statusCb;
};

} // namespace input
