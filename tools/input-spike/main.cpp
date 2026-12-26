#include "input/HidReport.h"
#include "input/MockLogInjector.h"
#include "input/WinRtHogpInjector.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

namespace {

void sleepMs(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

void sendKeyTap(input::IInputInjector &inj, uint8_t modifiers, uint8_t usage, int holdMs = 25) {
    input::KeyboardReport down{};
    down.modifiers = modifiers;
    down.keys[0] = usage;
    inj.sendKeyboardReport(down);
    sleepMs(holdMs);
    input::KeyboardReport up{};
    inj.sendKeyboardReport(up);
    sleepMs(20);
}

void sendConsumerTap(input::IInputInjector &inj, uint16_t usage, int holdMs = 60) {
    inj.sendConsumerReport({usage});
    sleepMs(holdMs);
    inj.sendConsumerReport({input::kConsumerNone});
    sleepMs(30);
}

void typeText(input::IInputInjector &inj, const std::string &text) {
    for (char ch : text) {
        auto ks = input::mapAsciiToHidKey(ch);
        if (ks.usage == 0) continue;
        sendKeyTap(inj, ks.modifiers, ks.usage, 18);
    }
}

void moveSquare(input::IInputInjector &inj) {
    const int stepsPerSide = 20;
    const double delta = 8.0;
    // Simulate rapid raw mouse polls to verify ~90 Hz coalescing!
    auto leg = [&](double dx, double dy) {
        for (int i = 0; i < stepsPerSide; ++i) {
            inj.queueMouseInput(dx, dy, 0.0, 0);
            sleepMs(8);
        }
    };
    leg(delta, 0);
    leg(0, delta);
    leg(-delta, 0);
    leg(0, -delta);
}

void printMenu() {
    std::printf(
        "\n--- Milestone 3 Composite HID Spike ---\n"
        "  m : Move mouse in a square (Report ID 1, coalesced)\n"
        "  c : Left click (Report ID 1)\n"
        "  s : Scroll down then up (Report ID 1, natural scroll)\n"
        "  k : Type 'hello from win-ios-mirror!' (Report ID 2)\n"
        "  g : Cmd+Space (Spotlight) (Report ID 2, GUI modifier)\n"
        "  h : Home button (Report ID 3, AC Home 0x0223)\n"
        "  u : Volume Up (Report ID 3, 0x00E9)\n"
        "  d : Volume Down (Report ID 3, 0x00EA)\n"
        "  + : Increase mouse sensitivity (+0.25)\n"
        "  - : Decrease mouse sensitivity (-0.25)\n"
        "  n : Toggle natural scroll inversion\n"
        "  q : Quit\n"
        "> ");
    std::fflush(stdout);
}

} // namespace

int main(int argc, char *argv[]) {
    bool useMock = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--mock") == 0) {
            useMock = true;
        }
    }

    std::unique_ptr<input::IInputInjector> injector;
    if (useMock) {
        injector = std::make_unique<input::MockLogInjector>();
    } else {
        injector = std::make_unique<input::WinRtHogpInjector>(true);
    }

    injector->setStatusCallback([](bool connected, const std::string &status) {
        std::printf("[STATUS] connected=%d %s\n", connected ? 1 : 0, status.c_str());
        std::fflush(stdout);
    });

    if (!injector->start()) {
        std::printf("Failed to start injector: %s\n", injector->statusText().c_str());
        return 1;
    }

    if (!useMock) {
        std::printf("\nOn your iPhone:\n"
                    "  NOTE: If previously paired with the mouse-only probe, tap 'Forget This Device'\n"
                    "        for 'LucasRazer' first so iOS reads the new composite Report Map!\n"
                    "  1. Keep AssistiveTouch ON\n"
                    "  2. Settings -> Bluetooth -> Pair 'LucasRazer'\n");
    }

    printMenu();
    int ch = 0;
    while ((ch = std::getchar()) != EOF) {
        if (ch == '\n' || ch == '\r' || ch == ' ') continue;
        if (ch == 'q') break;

        switch (ch) {
            case 'm': moveSquare(*injector); break;
            case 'c':
                injector->queueMouseInput(0, 0, 0, input::kMouseButtonLeft);
                sleepMs(40);
                injector->queueMouseInput(0, 0, 0, 0);
                break;
            case 's':
                for (int i = 0; i < 6; ++i) { injector->queueMouseInput(0, 0, -2, 0); sleepMs(35); }
                sleepMs(150);
                for (int i = 0; i < 6; ++i) { injector->queueMouseInput(0, 0, +2, 0); sleepMs(35); }
                break;
            case 'k': typeText(*injector, "hello from win-ios-mirror!"); break;
            case 'g': sendKeyTap(*injector, input::kModLGui, 0x2C, 40); break;
            case 'h': sendConsumerTap(*injector, input::kConsumerAcHome); break;
            case 'u': sendConsumerTap(*injector, input::kConsumerVolumeUp); break;
            case 'd': sendConsumerTap(*injector, input::kConsumerVolumeDown); break;
            case '+': {
                auto s = injector->settings();
                s.mouseSensitivity += 0.25;
                injector->setSettings(s);
                std::printf("mouseSensitivity = %.2f\n", s.mouseSensitivity);
                break;
            }
            case '-': {
                auto s = injector->settings();
                s.mouseSensitivity = (s.mouseSensitivity > 0.3) ? (s.mouseSensitivity - 0.25) : 0.25;
                injector->setSettings(s);
                std::printf("mouseSensitivity = %.2f\n", s.mouseSensitivity);
                break;
            }
            case 'n': {
                auto s = injector->settings();
                s.naturalScroll = !s.naturalScroll;
                injector->setSettings(s);
                std::printf("naturalScroll = %s\n", s.naturalScroll ? "ON" : "OFF");
                break;
            }
            default:
                std::printf("Unknown command '%c'\n", ch);
                break;
        }
        printMenu();
    }

    injector->stop();
    return 0;
}
