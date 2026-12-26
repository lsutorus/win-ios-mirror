#include "input/SerialHidInjector.h"

namespace input {

SerialHidInjector::SerialHidInjector(std::string portName) : m_portName(std::move(portName)) {}

bool SerialHidInjector::start() {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        cb = m_statusCb;
    }
    if (cb) cb(false, "SerialHidInjector stub (not implemented — WinRtHogpInjector is primary)");
    return false;
}

void SerialHidInjector::stop() {}

bool SerialHidInjector::isConnected() const { return false; }

std::string SerialHidInjector::statusText() const {
    return "Serial HID bridge not configured (optional fallback stub)";
}

void SerialHidInjector::setSettings(const InputSettings &settings) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_settings = settings;
}

InputSettings SerialHidInjector::settings() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings;
}

void SerialHidInjector::setStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_statusCb = std::move(cb);
}

void SerialHidInjector::queueMouseInput(double, double, double, uint8_t) {}
void SerialHidInjector::sendMouseReport(const MouseReport &) {}
void SerialHidInjector::sendKeyboardReport(const KeyboardReport &) {}
void SerialHidInjector::sendConsumerReport(const ConsumerReport &) {}

} // namespace input
