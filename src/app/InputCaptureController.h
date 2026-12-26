#pragma once

#include "input/IInputInjector.h"
#include "mirror/LetterboxMapper.h"

#include <QObject>
#include <array>
#include <cstdint>

namespace app {

// Manages Control Mode capture for a native HWND:
//   - Win32 Raw Input (WM_INPUT) for relative mouse deltas, buttons, and wheel
//   - WH_KEYBOARD_LL low-level keyboard hook (active ONLY while captured) so Win<->Cmd
//     shortcuts never trigger the Windows Start menu / Copilot / language switcher
//   - Physical-pixel ClipCursor strictly bounded to the active letterboxed video rect
//   - Balanced cursor hiding (ShowCursor / Qt::BlankCursor)
//   - Unconditional safe teardown on Ctrl+Alt+Space, focus loss, deactivate, exit, or crash
class InputCaptureController : public QObject {
    Q_OBJECT

public:
    explicit InputCaptureController(input::IInputInjector *injector, QObject *parent = nullptr);
    ~InputCaptureController() override;

    void setTargetHwnd(void *hwnd);
    void setInjector(input::IInputInjector *injector);

    bool isCaptured() const { return m_captured; }

    // Engages or disengages Control Mode. Safe to call repeatedly / idempotent.
    bool setCaptured(bool capture, const mirror::PhysicalRect &clipScreenPx = {});

    // Updates ClipCursor bounds live in physical screen pixels (e.g., on resize, move, or iPhone rotation).
    void updateClipRect(const mirror::PhysicalRect &clipScreenPx);

    // Call from MainWindow::nativeEvent(). Returns true if the message was consumed.
    bool handleNativeMessage(void *msgPtr);

    // Emergency release hook safe to call from std::set_terminate / shutdown.
    static void emergencyReleaseActive();

signals:
    void captureChanged(bool captured);

private:
    static long long __stdcall lowLevelKeyboardProc(int nCode, unsigned long long wParam, long long lParam);
    long long processKeyHook(int nCode, unsigned long long wParam, long long lParam);

    bool registerRawMouse(bool enable);
    void handleRawInput(void *lparam);
    void updateModifierState(uint32_t vk, bool isDown, bool isExtended);
    uint8_t buildHidModifiers() const;
    void addActiveKey(uint8_t usage);
    void removeActiveKey(uint8_t usage);
    void pushKeyboardReport();
    void releaseAllInputs();
    void applyClipRect(const mirror::PhysicalRect &rect);
    void hideSystemCursor();
    void restoreSystemCursor();

    input::IInputInjector *m_injector = nullptr;
    void *m_hwnd = nullptr;
    void *m_hook = nullptr; // HHOOK
    bool m_captured = false;
    bool m_rawInputRegistered = false;
    bool m_cursorHidden = false;
    uint8_t m_mouseButtons = 0;

    // Physical modifier tracking (independent bits for Left/Right keys).
    bool m_lCtrl = false, m_rCtrl = false;
    bool m_lShift = false, m_rShift = false;
    bool m_lAlt = false, m_rAlt = false;
    bool m_lWin = false, m_rWin = false;

    std::array<uint8_t, 6> m_activeKeys{};
    input::KeyboardReport m_lastSentKbd{};

    static InputCaptureController *s_activeInstance;
};

} // namespace app
