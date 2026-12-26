#include "app/InputCaptureController.h"
#include "app/MainWindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <cstdlib>
#include <exception>

int main(int argc, char *argv[]) {
    // Always unhook WH_KEYBOARD_LL and unclip the cursor on unexpected termination.
    std::set_terminate([]() {
        app::InputCaptureController::emergencyReleaseActive();
        std::abort();
    });

    QApplication app(argc, argv);
    app.setApplicationName("win-ios-mirror");
    app.setOrganizationName("lsutorus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Lightweight Windows AirPlay mirroring & BLE HID control for iPhone");
    parser.addHelpOption();

    QCommandLineOption nameOpt({"n", "name"}, "AirPlay receiver name", "name", "win-ios-mirror");
    QCommandLineOption sinkOpt({"s", "sink"}, "GStreamer video sink (d3d11videosink or d3d12videosink)", "sink", "d3d11videosink");
    QCommandLineOption decOpt("decoder", "GStreamer H.264 decoder (default: nvh264dec max-display-delay=0)", "decoder", "");
    QCommandLineOption resOpt("res", "AirPlay display resolution/rate, e.g. 1280x720@60 or 1920x1080@60", "res", "");
    QCommandLineOption mockOpt("mock-input", "Use MockLogInjector instead of BLE HID");
    parser.addOption(nameOpt);
    parser.addOption(sinkOpt);
    parser.addOption(decOpt);
    parser.addOption(resOpt);
    parser.addOption(mockOpt);
    parser.process(app);

    app::MainWindow window(parser.value(nameOpt), parser.value(sinkOpt),
                           parser.value(decOpt), parser.value(resOpt),
                           parser.isSet(mockOpt));
    window.show();

    const int rc = app.exec();
    app::InputCaptureController::emergencyReleaseActive();
    return rc;
}
