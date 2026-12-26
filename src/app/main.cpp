#include "app/MainWindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("win-ios-mirror");

    QCommandLineParser parser;
    parser.setApplicationDescription("Windows AirPlay mirroring & control for iPhone (Milestone 2 Video Spike)");
    parser.addHelpOption();

    QCommandLineOption nameOpt({"n", "name"}, "AirPlay receiver name", "name", "win-ios-mirror");
    QCommandLineOption sinkOpt({"s", "sink"}, "GStreamer video sink (d3d11videosink or d3d12videosink)", "sink", "d3d11videosink");
    parser.addOption(nameOpt);
    parser.addOption(sinkOpt);
    parser.process(app);

    app::MainWindow window(parser.value(nameOpt), parser.value(sinkOpt));
    window.show();

    return app.exec();
}
