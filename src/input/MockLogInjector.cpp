#include "input/MockLogInjector.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace input {

bool MockLogInjector::start() {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_running = true;
        cb = m_statusCb;
    }
    std::printf("[MockLogInjector] Started (sensitivity=%.2f, naturalScroll=%d, coalesce=%dHz)\n",
                m_settings.mouseSensitivity, m_settings.naturalScroll ? 1 : 0, m_settings.mouseCoalesceHz);
    std::fflush(stdout);
    if (cb) cb(true, "Mock connected");
    return true;
}

void MockLogInjector::stop() {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_running = false;
        cb = m_statusCb;
    }
    std::printf("[MockLogInjector] Stopped\n");
    std::fflush(stdout);
    if (cb) cb(false, "Mock stopped");
}

bool MockLogInjector::isConnected() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_running;
}

std::string MockLogInjector::statusText() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_running ? "Mock connected" : "Mock stopped";
}

void MockLogInjector::setSettings(const InputSettings &settings) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_settings = settings;
}

InputSettings MockLogInjector::settings() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings;
}

void MockLogInjector::setStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_statusCb = std::move(cb);
}

void MockLogInjector::queueMouseInput(double dx, double dy, double wheel, uint8_t buttons) {
    InputSettings cfg;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        cfg = m_settings;
        m_remX += dx * cfg.mouseSensitivity;
        m_remY += dy * cfg.mouseSensitivity;
        m_remWheel += cfg.naturalScroll ? -wheel : wheel;

        const int ix = std::clamp(static_cast<int>(std::trunc(m_remX)), -127, 127);
        const int iy = std::clamp(static_cast<int>(std::trunc(m_remY)), -127, 127);
        const int iw = std::clamp(static_cast<int>(std::trunc(m_remWheel)), -127, 127);
        m_remX -= ix;
        m_remY -= iy;
        m_remWheel -= iw;

        MouseReport report{buttons, static_cast<int8_t>(ix), static_cast<int8_t>(iy), static_cast<int8_t>(iw)};
        sendMouseReport(report);
    }
}

void MockLogInjector::sendMouseReport(const MouseReport &report) {
    std::printf("[Mock] MOUSE  btn=0x%02X dx=%+d dy=%+d wheel=%+d\n",
                report.buttons, static_cast<int>(report.dx), static_cast<int>(report.dy), static_cast<int>(report.wheel));
    std::fflush(stdout);
}

void MockLogInjector::sendKeyboardReport(const KeyboardReport &report) {
    std::printf("[Mock] KEY    mod=0x%02X keys=[%02X %02X %02X %02X %02X %02X]\n",
                report.modifiers, report.keys[0], report.keys[1], report.keys[2],
                report.keys[3], report.keys[4], report.keys[5]);
    std::fflush(stdout);
}

void MockLogInjector::sendConsumerReport(const ConsumerReport &report) {
    std::printf("[Mock] CONS   usage=0x%04X\n", report.usage);
    std::fflush(stdout);
}

} // namespace input
