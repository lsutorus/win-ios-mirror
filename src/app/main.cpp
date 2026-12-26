#include "app/InputCaptureController.h"
#include "app/MainWindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <cstdlib>
#include <exception>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

void configurePortableGStreamerEnv() {
    wchar_t exePath[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }
    const QString exeDir = QFileInfo(QString::fromWCharArray(exePath, static_cast<int>(len))).absolutePath();
    const QString pluginDir = QDir(exeDir).filePath("lib/gstreamer-1.0");
    if (QDir(pluginDir).exists()) {
        const QByteArray nativePlugins = QDir::toNativeSeparators(pluginDir).toUtf8();
        _putenv_s("GST_PLUGIN_SYSTEM_PATH_1_0", nativePlugins.constData());
        _putenv_s("GST_PLUGIN_PATH_1_0", nativePlugins.constData());
        _putenv_s("GST_PLUGIN_PATH", nativePlugins.constData());
        const QByteArray regPath = QDir::toNativeSeparators(QDir::temp().filePath("win-ios-mirror-gst-registry.bin")).toUtf8();
        _putenv_s("GST_REGISTRY_1_0", regPath.constData());
    }
}

} // namespace

int main(int argc, char *argv[]) {
    // Always unhook WH_KEYBOARD_LL and unclip the cursor on unexpected termination.
    std::set_terminate([]() {
        app::InputCaptureController::emergencyReleaseActive();
        std::abort();
    });

    configurePortableGStreamerEnv();

    QApplication app(argc, argv);
    app.setApplicationName("win-ios-mirror");
    app.setOrganizationName("lsutorus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Lightweight Windows AirPlay mirroring & BLE HID control for iPhone");
    parser.addHelpOption();

    QCommandLineOption nameOpt({"n", "name"}, "AirPlay receiver name", "name", "win-ios-mirror");
    QCommandLineOption sinkOpt({"s", "sink"}, "GStreamer video sink (d3d11videosink or d3d12videosink)", "sink", "d3d11videosink");
    QCommandLineOption decOpt("decoder", "Override H.264 decoder (default: auto-detect nvh264dec -> d3d11/d3d12 -> avdec_h264)", "decoder", "");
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
