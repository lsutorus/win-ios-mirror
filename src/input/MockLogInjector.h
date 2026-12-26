#pragma once

#include "input/IInputInjector.h"

#include <mutex>

namespace input {

// Logs HID reports to stdout for testing capture/mapping without Bluetooth.
class MockLogInjector final : public IInputInjector {
public:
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
    mutable std::mutex m_mutex;
    bool m_running = false;
    InputSettings m_settings{};
    StatusCallback m_statusCb;
    double m_remX = 0.0;
    double m_remY = 0.0;
    double m_remWheel = 0.0;
};

} // namespace input
