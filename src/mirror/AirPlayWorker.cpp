#include "mirror/AirPlayWorker.h"

#include "uxplay_api.h"

#include <QByteArray>
#include <vector>

namespace mirror {

AirPlayWorker::AirPlayWorker(QObject *parent) : QThread(parent) {}

AirPlayWorker::~AirPlayWorker() {
    stopAirplay();
    wait();
}

void AirPlayWorker::setVideoHwnd(void *hwnd) {
    m_hwnd = hwnd;
}

void AirPlayWorker::setArgs(const QStringList &args) {
    m_args = args;
}

void AirPlayWorker::onVideoSizeFromGst(int width, int height, void *userData) {
    auto *self = static_cast<AirPlayWorker *>(userData);
    if (self) {
        emit self->videoSizeChanged(width, height);
    }
}

void AirPlayWorker::run() {
    m_stopping.store(false);

    uxplay_set_video_hwnd(m_hwnd);
    uxplay_set_video_size_callback(&AirPlayWorker::onVideoSizeFromGst, this);

    std::vector<QByteArray> argBytes;
    std::vector<char *> argv;
    argBytes.reserve(static_cast<size_t>(m_args.size()) + 1);
    argv.reserve(static_cast<size_t>(m_args.size()) + 2);

    argBytes.push_back(QByteArray("uxplay"));
    argv.push_back(argBytes.back().data());

    for (const auto &arg : m_args) {
        if (arg.trimmed().isEmpty()) {
            continue;
        }
        argBytes.push_back(arg.toUtf8());
        argv.push_back(argBytes.back().data());
    }

    const int argc = static_cast<int>(argv.size());
    argv.push_back(nullptr);

    emit started();
    const int ret = start_uxplay(argc, argv.data());
    if (ret != 0 && !m_stopping.load()) {
        emit errorOccurred(QString("libuxplay exited with code %1").arg(ret));
    }

    uxplay_set_video_size_callback(nullptr, nullptr);
    uxplay_set_video_hwnd(nullptr);
    emit stopped();
}

void AirPlayWorker::stopAirplay() {
    if (m_stopping.exchange(true)) {
        return;
    }
    requestInterruption();
    stop_uxplay();
}

void AirPlayWorker::exposeVideo() {
    uxplay_expose_video();
}

} // namespace mirror
