#include "input/HidReport.h"

namespace input {

const std::vector<uint8_t> &compositeHidReportMap() {
    static const std::vector<uint8_t> kMap = {
        // ---- Report ID 1: Mouse ----
        0x05, 0x01,                    // Usage Page (Generic Desktop)
        0x09, 0x02,                    // Usage (Mouse)
        0xA1, 0x01,                    // Collection (Application)
        0x85, kReportIdMouse,          //   Report ID (1)
        0x09, 0x01,                    //   Usage (Pointer)
        0xA1, 0x00,                    //   Collection (Physical)
        0x05, 0x09,                    //     Usage Page (Button)
        0x19, 0x01,                    //     Usage Minimum (Button 1)
        0x29, 0x03,                    //     Usage Maximum (Button 3)
        0x15, 0x00,                    //     Logical Minimum (0)
        0x25, 0x01,                    //     Logical Maximum (1)
        0x95, 0x03,                    //     Report Count (3)
        0x75, 0x01,                    //     Report Size (1)
        0x81, 0x02,                    //     Input (Data, Variable, Absolute)
        0x95, 0x01,                    //     Report Count (1)
        0x75, 0x05,                    //     Report Size (5)
        0x81, 0x03,                    //     Input (Constant)
        0x05, 0x01,                    //     Usage Page (Generic Desktop)
        0x09, 0x30,                    //     Usage (X)
        0x09, 0x31,                    //     Usage (Y)
        0x09, 0x38,                    //     Usage (Wheel)
        0x15, 0x81,                    //     Logical Minimum (-127)
        0x25, 0x7F,                    //     Logical Maximum (127)
        0x75, 0x08,                    //     Report Size (8)
        0x95, 0x03,                    //     Report Count (3)
        0x81, 0x06,                    //     Input (Data, Variable, Relative)
        0xC0,                          //   End Collection (Physical)
        0xC0,                          // End Collection (Application)

        // ---- Report ID 2: Keyboard (6KRO) ----
        0x05, 0x01,                    // Usage Page (Generic Desktop)
        0x09, 0x06,                    // Usage (Keyboard)
        0xA1, 0x01,                    // Collection (Application)
        0x85, kReportIdKeyboard,       //   Report ID (2)
        0x05, 0x07,                    //   Usage Page (Keyboard/Keypad)
        0x19, 0xE0,                    //   Usage Minimum (Left Control)
        0x29, 0xE7,                    //   Usage Maximum (Right GUI)
        0x15, 0x00,                    //   Logical Minimum (0)
        0x25, 0x01,                    //   Logical Maximum (1)
        0x75, 0x01,                    //   Report Size (1)
        0x95, 0x08,                    //   Report Count (8)
        0x81, 0x02,                    //   Input (Data, Variable, Absolute) - Modifier byte
        0x95, 0x01,                    //   Report Count (1)
        0x75, 0x08,                    //   Report Size (8)
        0x81, 0x01,                    //   Input (Constant) - Reserved byte
        0x95, 0x06,                    //   Report Count (6)
        0x75, 0x08,                    //   Report Size (8)
        0x15, 0x00,                    //   Logical Minimum (0)
        0x25, 0x65,                    //   Logical Maximum (101)
        0x05, 0x07,                    //   Usage Page (Keyboard/Keypad)
        0x19, 0x00,                    //   Usage Minimum (0)
        0x29, 0x65,                    //   Usage Maximum (101)
        0x81, 0x00,                    //   Input (Data, Array, Absolute) - 6 key slots
        0xC0,                          // End Collection (Application)

        // ---- Report ID 3: Consumer Control (16-bit usage) ----
        0x05, 0x0C,                    // Usage Page (Consumer Devices)
        0x09, 0x01,                    // Usage (Consumer Control)
        0xA1, 0x01,                    // Collection (Application)
        0x85, kReportIdConsumer,       //   Report ID (3)
        0x15, 0x00,                    //   Logical Minimum (0)
        0x26, 0xFF, 0x03,              //   Logical Maximum (0x03FF)
        0x19, 0x00,                    //   Usage Minimum (0)
        0x2A, 0xFF, 0x03,              //   Usage Maximum (0x03FF)
        0x75, 0x10,                    //   Report Size (16)
        0x95, 0x01,                    //   Report Count (1)
        0x81, 0x00,                    //   Input (Data, Array, Absolute)
        0xC0,                          // End Collection (Application)
    };
    return kMap;
}

uint8_t mapWinVkToHidUsage(uint32_t vk) {
    // Letters A..Z -> HID 0x04..0x1D
    if (vk >= 'A' && vk <= 'Z') {
        return static_cast<uint8_t>(0x04 + (vk - 'A'));
    }
    // Digits 1..9 -> HID 0x1E..0x26, 0 -> 0x27
    if (vk >= '1' && vk <= '9') {
        return static_cast<uint8_t>(0x1E + (vk - '1'));
    }
    if (vk == '0') {
        return 0x27;
    }
    // Function keys F1..F12 -> HID 0x3A..0x45
    if (vk >= 0x70 && vk <= 0x7B) {
        return static_cast<uint8_t>(0x3A + (vk - 0x70));
    }

    switch (vk) {
        case 0x0D: return 0x28; // VK_RETURN
        case 0x1B: return 0x29; // VK_ESCAPE
        case 0x08: return 0x2A; // VK_BACK
        case 0x09: return 0x2B; // VK_TAB
        case 0x20: return 0x2C; // VK_SPACE
        case 0xBD: return 0x2D; // VK_OEM_MINUS (-/_)
        case 0xBB: return 0x2E; // VK_OEM_PLUS (=/+)
        case 0xDB: return 0x2F; // VK_OEM_4 ([/{)
        case 0xDD: return 0x30; // VK_OEM_6 (]/})
        case 0xDC: return 0x31; // VK_OEM_5 (\|)
        case 0xBA: return 0x33; // VK_OEM_1 (;/:)
        case 0xDE: return 0x34; // VK_OEM_7 ('/")
        case 0xC0: return 0x35; // VK_OEM_3 (`/~)
        case 0xBC: return 0x36; // VK_OEM_COMMA (,</)
        case 0xBE: return 0x37; // VK_OEM_PERIOD (./>)
        case 0xBF: return 0x38; // VK_OEM_2 (//?)
        case 0x14: return 0x39; // VK_CAPITAL (Caps Lock)
        case 0x2C: return 0x46; // VK_SNAPSHOT (Print Screen)
        case 0x91: return 0x47; // VK_SCROLL
        case 0x13: return 0x48; // VK_PAUSE
        case 0x2D: return 0x49; // VK_INSERT
        case 0x24: return 0x4A; // VK_HOME
        case 0x21: return 0x4B; // VK_PRIOR (Page Up)
        case 0x2E: return 0x4C; // VK_DELETE
        case 0x23: return 0x4D; // VK_END
        case 0x22: return 0x4E; // VK_NEXT (Page Down)
        case 0x27: return 0x4F; // VK_RIGHT
        case 0x25: return 0x50; // VK_LEFT
        case 0x28: return 0x51; // VK_DOWN
        case 0x26: return 0x52; // VK_UP
        default:   return 0;
    }
}

KeyStroke mapAsciiToHidKey(char ch) {
    if (ch >= 'a' && ch <= 'z') {
        return {0, static_cast<uint8_t>(0x04 + (ch - 'a'))};
    }
    if (ch >= 'A' && ch <= 'Z') {
        return {kModLShift, static_cast<uint8_t>(0x04 + (ch - 'A'))};
    }
    if (ch >= '1' && ch <= '9') {
        return {0, static_cast<uint8_t>(0x1E + (ch - '1'))};
    }
    switch (ch) {
        case '0':  return {0, 0x27};
        case '\n': return {0, 0x28};
        case '\r': return {0, 0x28};
        case '\b': return {0, 0x2A};
        case '\t': return {0, 0x2B};
        case ' ':  return {0, 0x2C};
        case '-':  return {0, 0x2D};
        case '_':  return {kModLShift, 0x2D};
        case '=':  return {0, 0x2E};
        case '+':  return {kModLShift, 0x2E};
        case '[':  return {0, 0x2F};
        case '{':  return {kModLShift, 0x2F};
        case ']':  return {0, 0x30};
        case '}':  return {kModLShift, 0x30};
        case '\\': return {0, 0x31};
        case '|':  return {kModLShift, 0x31};
        case ';':  return {0, 0x33};
        case ':':  return {kModLShift, 0x33};
        case '\'': return {0, 0x34};
        case '"':  return {kModLShift, 0x34};
        case '`':  return {0, 0x35};
        case '~':  return {kModLShift, 0x35};
        case ',':  return {0, 0x36};
        case '<':  return {kModLShift, 0x36};
        case '.':  return {0, 0x37};
        case '>':  return {kModLShift, 0x37};
        case '/':  return {0, 0x38};
        case '?':  return {kModLShift, 0x38};
        case '!':  return {kModLShift, 0x1E};
        case '@':  return {kModLShift, 0x1F};
        case '#':  return {kModLShift, 0x20};
        case '$':  return {kModLShift, 0x21};
        case '%':  return {kModLShift, 0x22};
        case '^':  return {kModLShift, 0x23};
        case '&':  return {kModLShift, 0x24};
        case '*':  return {kModLShift, 0x25};
        case '(':  return {kModLShift, 0x26};
        case ')':  return {kModLShift, 0x27};
        default:   return {0, 0};
    }
}

} // namespace input
