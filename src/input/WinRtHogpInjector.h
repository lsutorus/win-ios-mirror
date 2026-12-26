#pragma once

#include "input/IInputInjector.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <variant>

namespace input {

// Primary input backend for Windows 11: native WinRT BLE HID-over-GATT (0x1812 + 0x180F).
//
// Publishes a composite HID Report Map from day one:
//   - Report ID 1: Mouse    (0x2A4D + 0x2908 [0x01, 0x01])
//   - Report ID 2: Keyboard (0x2A4D + 0x2908 [0x02, 0x01])
//   - Report ID 3: Consumer (0x2A4D + 0x2908 [0x03, 0x01])
//
// Coalesces/throttles relative WM_INPUT mouse deltas at ~60-100 Hz (default 90 Hz) on a dedicated
// MTA worker thread so NotifyValueAsync never backs up the WinRT BLE notification queue.
// Button press/release edges, keyboard reports, and consumer keys are flushed immediately.
class WinRtHogpInjector final : public IInputInjector {
public:
    explicit WinRtHogpInjector(bool verboseLogging = true);
    ~WinRtHogpInjector() override;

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
    struct Impl;
    using ImmediateEvent = std::variant<MouseReport, KeyboardReport, ConsumerReport>;

    void workerLoop();
    void setStatus(bool connected, const std::string &text);

    bool m_verbose = true;
    std::unique_ptr<Impl> m_impl;

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_running = false;
    bool m_stopRequested = false;
    bool m_startComplete = false;
    bool m_startOk = false;

    std::atomic_bool m_connected{false};
    std::string m_statusText{"Idle"};
    InputSettings m_settings{};
    StatusCallback m_statusCb;

    // Coalesced mouse delta accumulator (in scaled fractional units).
    double m_accumX = 0.0;
    double m_accumY = 0.0;
    double m_accumWheel = 0.0;
    uint8_t m_pendingButtons = 0;
    uint8_t m_lastSentButtons = 0;
    bool m_mouseDirty = false;
    bool m_buttonEdgePending = false;

    // Non-coalesced queue for keyboard, consumer control, and direct mouse reports.
    std::deque<ImmediateEvent> m_eventQueue;

    std::thread m_worker;
};

} // namespace input
