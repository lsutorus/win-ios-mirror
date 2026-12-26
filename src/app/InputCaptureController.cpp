#include "app/InputCaptureController.h"

#include <QMetaObject>

#include <algorithm>
#include <cstring>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace app {

InputCaptureController *InputCaptureController::s_activeInstance = nullptr;

namespace {

constexpr USHORT kHidUsagePageGeneric = 0x01;
constexpr USHORT kHidUsageGenericMouse = 0x02;

bool isRightExtendedModifier(uint32_t vk, DWORD flags) {
    if (vk == VK_RCONTROL || vk == VK_RMENU || vk == VK_RSHIFT || vk == VK_RWIN) {
        return true;
    }
    return (flags & LLKHF_EXTENDED) != 0;
}

} // namespace

InputCaptureController::InputCaptureController(input::IInputInjector *injector, QObject *parent)
    : QObject(parent),
      m_injector(injector) {}

InputCaptureController::~InputCaptureController() {
    setCaptured(false);
    if (s_activeInstance == this) {
        s_activeInstance = nullptr;
    }
}

void InputCaptureController::setTargetHwnd(void *hwnd) {
    if (m_captured && m_hwnd != hwnd) {
        setCaptured(false);
    }
    m_hwnd = hwnd;
}

void InputCaptureController::setInjector(input::IInputInjector *injector) {
    m_injector = injector;
}

void InputCaptureController::emergencyReleaseActive() {
    if (s_activeInstance) {
        if (s_activeInstance->m_hook) {
            UnhookWindowsHookEx(static_cast<HHOOK>(s_activeInstance->m_hook));
            s_activeInstance->m_hook = nullptr;
        }
        ClipCursor(nullptr);
        if (s_activeInstance->m_cursorHidden) {
            ShowCursor(TRUE);
            s_activeInstance->m_cursorHidden = false;
        }
    } else {
        ClipCursor(nullptr);
    }
}

bool InputCaptureController::setCaptured(bool capture, const mirror::PhysicalRect &clipScreenPx) {
    if (capture == m_captured) {
        if (capture && clipScreenPx.isValid()) {
            applyClipRect(clipScreenPx);
        }
        return m_captured;
    }

    if (capture) {
        if (!m_hwnd) {
            return false;
        }
        s_activeInstance = this;
        m_lCtrl = m_rCtrl = m_lShift = m_rShift = m_lAlt = m_rAlt = m_lWin = m_rWin = false;
        m_activeKeys.fill(0);
        m_lastSentKbd = {};
        m_mouseButtons = 0;

        // Install WH_KEYBOARD_LL strictly while Control Mode is active.
        HHOOK hook = SetWindowsHookExW(
            WH_KEYBOARD_LL,
            reinterpret_cast<HOOKPROC>(&InputCaptureController::lowLevelKeyboardProc),
            GetModuleHandleW(nullptr),
            0);
        if (!hook) {
            return false;
        }
        m_hook = hook;

        registerRawMouse(true);
        if (clipScreenPx.isValid()) {
            applyClipRect(clipScreenPx);
        }
        hideSystemCursor();
        m_captured = true;
        emit captureChanged(true);
        return true;
    }

    // Disengage cleanly in safe order: release remote inputs, unhook, unclip, restore cursor.
    m_captured = false;
    releaseAllInputs();

    if (m_hook) {
        UnhookWindowsHookEx(static_cast<HHOOK>(m_hook));
        m_hook = nullptr;
    }
    if (m_rawInputRegistered) {
        registerRawMouse(false);
    }
    ClipCursor(nullptr);
    restoreSystemCursor();

    if (s_activeInstance == this) {
        s_activeInstance = nullptr;
    }
    emit captureChanged(false);
    return false;
}

void InputCaptureController::updateClipRect(const mirror::PhysicalRect &clipScreenPx) {
    if (m_captured && clipScreenPx.isValid()) {
        applyClipRect(clipScreenPx);
    }
}

void InputCaptureController::applyClipRect(const mirror::PhysicalRect &rect) {
    RECT rc{};
    rc.left = rect.x;
    rc.top = rect.y;
    rc.right = rect.x + rect.width;
    rc.bottom = rect.y + rect.height;
    ClipCursor(&rc);
}

void InputCaptureController::hideSystemCursor() {
    if (!m_cursorHidden) {
        ShowCursor(FALSE);
        m_cursorHidden = true;
    }
}

void InputCaptureController::restoreSystemCursor() {
    if (m_cursorHidden) {
        ShowCursor(TRUE);
        m_cursorHidden = false;
    }
}

bool InputCaptureController::registerRawMouse(bool enable) {
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = kHidUsagePageGeneric;
    rid.usUsage = kHidUsageGenericMouse;
    if (enable) {
        rid.dwFlags = 0; // Deliver WM_INPUT only while focused in our window
        rid.hwndTarget = static_cast<HWND>(m_hwnd);
    } else {
        rid.dwFlags = RIDEV_REMOVE;
        rid.hwndTarget = nullptr;
    }
    const BOOL ok = RegisterRawInputDevices(&rid, 1, sizeof(rid));
    m_rawInputRegistered = (enable && ok);
    return ok != FALSE;
}

bool InputCaptureController::handleNativeMessage(void *msgPtr) {
    auto *msg = static_cast<MSG *>(msgPtr);
    if (!msg) {
        return false;
    }

    if (msg->message == WM_INPUT && m_captured) {
        handleRawInput(reinterpret_cast<void *>(msg->lParam));
        return true;
    }

    if (m_captured) {
        if ((msg->message == WM_ACTIVATEAPP && msg->wParam == FALSE) ||
            msg->message == WM_KILLFOCUS ||
            msg->message == WM_ENTERSIZEMOVE) {
            setCaptured(false);
        }
    }
    return false;
}

void InputCaptureController::handleRawInput(void *lparam) {
    if (!m_injector || !m_captured) {
        return;
    }
    HRAWINPUT hRaw = static_cast<HRAWINPUT>(lparam);
    UINT size = 0;
    if (GetRawInputData(hRaw, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0 || size == 0) {
        return;
    }
    std::vector<BYTE> buffer(size);
    if (GetRawInputData(hRaw, RID_INPUT, buffer.data(), &size, sizeof(RAWINPUTHEADER)) != size) {
        return;
    }

    const auto *raw = reinterpret_cast<const RAWINPUT *>(buffer.data());
    if (raw->header.dwType != RIM_TYPEMOUSE) {
        return;
    }

    const RAWMOUSE &mouse = raw->data.mouse;
    double dx = 0.0;
    double dy = 0.0;
    if ((mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0) {
        dx = static_cast<double>(mouse.lLastX);
        dy = static_cast<double>(mouse.lLastY);
    }

    const USHORT bf = mouse.usButtonFlags;
    if (bf & RI_MOUSE_LEFT_BUTTON_DOWN)   m_mouseButtons |= input::kMouseButtonLeft;
    if (bf & RI_MOUSE_LEFT_BUTTON_UP)     m_mouseButtons &= static_cast<uint8_t>(~input::kMouseButtonLeft);
    if (bf & RI_MOUSE_RIGHT_BUTTON_DOWN)  m_mouseButtons |= input::kMouseButtonRight;
    if (bf & RI_MOUSE_RIGHT_BUTTON_UP)    m_mouseButtons &= static_cast<uint8_t>(~input::kMouseButtonRight);
    if (bf & RI_MOUSE_MIDDLE_BUTTON_DOWN) m_mouseButtons |= input::kMouseButtonMiddle;
    if (bf & RI_MOUSE_MIDDLE_BUTTON_UP)   m_mouseButtons &= static_cast<uint8_t>(~input::kMouseButtonMiddle);

    double wheelNotches = 0.0;
    if (bf & RI_MOUSE_WHEEL) {
        const short delta = static_cast<short>(mouse.usButtonData);
        wheelNotches = static_cast<double>(delta) / static_cast<double>(WHEEL_DELTA);
    }

    m_injector->queueMouseInput(dx, dy, wheelNotches, m_mouseButtons);
}

long long __stdcall InputCaptureController::lowLevelKeyboardProc(int nCode,
                                                                 unsigned long long wParam,
                                                                 long long lParam) {
    if (nCode == HC_ACTION && s_activeInstance && s_activeInstance->m_captured) {
        return s_activeInstance->processKeyHook(nCode, wParam, lParam);
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

long long InputCaptureController::processKeyHook(int nCode, unsigned long long wParam, long long lParam) {
    const auto *kbd = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
    // Let our own/injected synthetic events pass through untouched.
    if (!kbd || (kbd->flags & LLKHF_INJECTED)) {
        return CallNextHookEx(static_cast<HHOOK>(m_hook), nCode, wParam, lParam);
    }

    const bool isDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    const bool isUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
    if (!isDown && !isUp) {
        return CallNextHookEx(static_cast<HHOOK>(m_hook), nCode, wParam, lParam);
    }

    const uint32_t vk = kbd->vkCode;
    const bool isExt = isRightExtendedModifier(vk, kbd->flags);

    // Track modifiers first.
    if (vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_CONTROL ||
        vk == VK_LSHIFT   || vk == VK_RSHIFT   || vk == VK_SHIFT   ||
        vk == VK_LMENU    || vk == VK_RMENU    || vk == VK_MENU    ||
        vk == VK_LWIN     || vk == VK_RWIN) {
        updateModifierState(vk, isDown, isExt);
        pushKeyboardReport();
        return 1; // Swallow modifier so Windows Start / Copilot / Alt menu never triggers.
    }

    // Let plain Alt+Tab pass straight to Windows while releasing Control Mode cleanly.
    // (Keep Win+Tab swallowed so Cmd+Tab works as the iOS App Switcher.)
    const bool ctrlHeld = (m_lCtrl || m_rCtrl);
    const bool altHeld = (m_lAlt || m_rAlt);
    const bool winHeld = (m_lWin || m_rWin);
    if (isDown && vk == VK_TAB && altHeld && !ctrlHeld && !winHeld) {
        QMetaObject::invokeMethod(this, [this]() { setCaptured(false); }, Qt::QueuedConnection);
        return CallNextHookEx(static_cast<HHOOK>(m_hook), nCode, wParam, lParam);
    }

    // Exit Control Mode cleanly on Ctrl+Alt+Space (never call Unhook inside the hook callback).
    if (isDown && vk == VK_SPACE && ctrlHeld && altHeld) {
        QMetaObject::invokeMethod(this, [this]() { setCaptured(false); }, Qt::QueuedConnection);
        return 1;
    }

    const uint8_t usage = input::mapWinVkToHidUsage(vk);
    if (usage != 0) {
        if (isDown) {
            addActiveKey(usage);
        } else {
            removeActiveKey(usage);
        }
        pushKeyboardReport();
        return 1; // Swallow keystroke while captured.
    }

    return 1;
}

void InputCaptureController::updateModifierState(uint32_t vk, bool isDown, bool isExtended) {
    switch (vk) {
        case VK_LCONTROL: m_lCtrl = isDown; break;
        case VK_RCONTROL: m_rCtrl = isDown; break;
        case VK_CONTROL:  if (isExtended) m_rCtrl = isDown; else m_lCtrl = isDown; break;
        case VK_LSHIFT:   m_lShift = isDown; break;
        case VK_RSHIFT:   m_rShift = isDown; break;
        case VK_SHIFT:    if (isExtended) m_rShift = isDown; else m_lShift = isDown; break;
        case VK_LMENU:    m_lAlt = isDown; break;
        case VK_RMENU:    m_rAlt = isDown; break;
        case VK_MENU:     if (isExtended) m_rAlt = isDown; else m_lAlt = isDown; break;
        case VK_LWIN:     m_lWin = isDown; break;
        case VK_RWIN:     m_rWin = isDown; break;
        default: break;
    }
}

uint8_t InputCaptureController::buildHidModifiers() const {
    const bool winToCmd = m_injector ? m_injector->settings().winToCmdMapping : true;
    uint8_t mod = 0;
    if (m_lShift) mod |= input::kModLShift;
    if (m_rShift) mod |= input::kModRShift;
    if (m_lAlt)   mod |= input::kModLAlt;   // Opt on iOS
    if (m_rAlt)   mod |= input::kModRAlt;   // Opt on iOS

    if (winToCmd) {
        // Default: Win -> Cmd (GUI), Ctrl -> Ctrl
        if (m_lCtrl) mod |= input::kModLCtrl;
        if (m_rCtrl) mod |= input::kModRCtrl;
        if (m_lWin)  mod |= input::kModLGui;
        if (m_rWin)  mod |= input::kModRGui;
    } else {
        // Alternative: Ctrl -> Cmd (GUI), Win -> Ctrl
        if (m_lCtrl) mod |= input::kModLGui;
        if (m_rCtrl) mod |= input::kModRGui;
        if (m_lWin)  mod |= input::kModLCtrl;
        if (m_rWin)  mod |= input::kModRCtrl;
    }
    return mod;
}

void InputCaptureController::addActiveKey(uint8_t usage) {
    for (uint8_t k : m_activeKeys) {
        if (k == usage) return;
    }
    for (uint8_t &k : m_activeKeys) {
        if (k == 0) {
            k = usage;
            return;
        }
    }
}

void InputCaptureController::removeActiveKey(uint8_t usage) {
    for (uint8_t &k : m_activeKeys) {
        if (k == usage) {
            k = 0;
        }
    }
}

void InputCaptureController::pushKeyboardReport() {
    if (!m_injector) {
        return;
    }
    input::KeyboardReport report{};
    report.modifiers = buildHidModifiers();
    report.keys = m_activeKeys;

    if (report.modifiers == m_lastSentKbd.modifiers && report.keys == m_lastSentKbd.keys) {
        return;
    }
    m_lastSentKbd = report;
    m_injector->sendKeyboardReport(report);
}

void InputCaptureController::releaseAllInputs() {
    m_lCtrl = m_rCtrl = m_lShift = m_rShift = m_lAlt = m_rAlt = m_lWin = m_rWin = false;
    m_activeKeys.fill(0);
    m_mouseButtons = 0;
    m_lastSentKbd = {};
    if (m_injector) {
        m_injector->sendKeyboardReport({});
        m_injector->sendMouseReport({});
    }
}

} // namespace app
