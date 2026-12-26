#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace input {

// Composite HID Report IDs (defined together from day one to avoid iOS GATT Report Map caching).
constexpr uint8_t kReportIdMouse = 1;
constexpr uint8_t kReportIdKeyboard = 2;
constexpr uint8_t kReportIdConsumer = 3;

// HID mouse button bits (Report ID 1, byte 0).
constexpr uint8_t kMouseButtonLeft = 1u << 0;
constexpr uint8_t kMouseButtonRight = 1u << 1;
constexpr uint8_t kMouseButtonMiddle = 1u << 2;

// HID keyboard modifier bits (Report ID 2, byte 0).
constexpr uint8_t kModLCtrl = 1u << 0;
constexpr uint8_t kModLShift = 1u << 1;
constexpr uint8_t kModLAlt = 1u << 2;   // Opt on iOS
constexpr uint8_t kModLGui = 1u << 3;   // Cmd on iOS
constexpr uint8_t kModRCtrl = 1u << 4;
constexpr uint8_t kModRShift = 1u << 5;
constexpr uint8_t kModRAlt = 1u << 6;   // Opt on iOS
constexpr uint8_t kModRGui = 1u << 7;   // Cmd on iOS

// Common Consumer Control 16-bit HID usages (Usage Page 0x0C, Report ID 3).
constexpr uint16_t kConsumerNone = 0x0000;
constexpr uint16_t kConsumerPower = 0x0030;
constexpr uint16_t kConsumerMenu = 0x0040;
constexpr uint16_t kConsumerBrightnessDown = 0x0070;
constexpr uint16_t kConsumerBrightnessUp = 0x006F;
constexpr uint16_t kConsumerScanNext = 0x00B5;
constexpr uint16_t kConsumerScanPrev = 0x00B6;
constexpr uint16_t kConsumerEject = 0x00B8;        // Toggle on-screen keyboard on iOS
constexpr uint16_t kConsumerPlayPause = 0x00CD;
constexpr uint16_t kConsumerMute = 0x00E2;
constexpr uint16_t kConsumerVolumeUp = 0x00E9;
constexpr uint16_t kConsumerVolumeDown = 0x00EA;
constexpr uint16_t kConsumerAcSearch = 0x0221;
constexpr uint16_t kConsumerAcHome = 0x0223;
constexpr uint16_t kConsumerAcBack = 0x0224;

// 4-byte payload for Report ID 1 (excluding Report ID byte, which is carried by descriptor 0x2908).
struct MouseReport {
    uint8_t buttons = 0;
    int8_t dx = 0;
    int8_t dy = 0;
    int8_t wheel = 0;

    std::array<uint8_t, 4> toBytes() const {
        return {
            buttons,
            static_cast<uint8_t>(dx),
            static_cast<uint8_t>(dy),
            static_cast<uint8_t>(wheel),
        };
    }
};

// 8-byte standard 6KRO boot-compatible payload for Report ID 2.
struct KeyboardReport {
    uint8_t modifiers = 0;
    uint8_t reserved = 0;
    std::array<uint8_t, 6> keys{};

    std::array<uint8_t, 8> toBytes() const {
        return {
            modifiers,
            reserved,
            keys[0], keys[1], keys[2], keys[3], keys[4], keys[5],
        };
    }
};

// 2-byte little-endian payload for Report ID 3 (Consumer Control 16-bit usage).
struct ConsumerReport {
    uint16_t usage = 0;

    std::array<uint8_t, 2> toBytes() const {
        return {
            static_cast<uint8_t>(usage & 0xFFu),
            static_cast<uint8_t>((usage >> 8) & 0xFFu),
        };
    }
};

// User-tunable pointer & keyboard settings for iOS AssistiveTouch responsiveness.
struct InputSettings {
    double mouseSensitivity = 1.0;     // multiplier applied to raw deltas before int8 clamp
    bool naturalScroll = true;         // inverts vertical scroll wheel direction to match iOS
    bool winToCmdMapping = true;       // maps Win -> Cmd (GUI) and Alt -> Opt (Alt); false swaps Ctrl <-> Cmd
    int mouseCoalesceHz = 90;          // 60..100 Hz BLE notification throttling for WM_INPUT deltas
};

// Composite HID Report Map containing:
//   - Report ID 1: Mouse (3 buttons + 5-bit pad, int8 X, int8 Y, int8 Wheel)
//   - Report ID 2: Keyboard (8-bit modifiers, 1 reserved byte, 6-key rollover)
//   - Report ID 3: Consumer Control (1x 16-bit usage array, 0x0000..0x03FF)
const std::vector<uint8_t> &compositeHidReportMap();

// Maps a Windows Virtual-Key code (VK_*) to a USB HID Keyboard/Keypad usage code (0 if unmapped).
uint8_t mapWinVkToHidUsage(uint32_t vk);

// Maps a single ASCII character to (modifier bits, HID usage code). Returns usage 0 if unsupported.
struct KeyStroke {
    uint8_t modifiers = 0;
    uint8_t usage = 0;
};
KeyStroke mapAsciiToHidKey(char ch);

} // namespace input
