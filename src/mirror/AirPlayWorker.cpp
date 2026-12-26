#include "mirror/AirPlayWorker.h"

#include "uxplay_api.h"

#include <QByteArray>
#include <QDebug>
#include <gst/gst.h>
#include <vector>

namespace mirror {

namespace {

bool canInitGstreamerElement(const char *factoryName) {
    GstElement *el = gst_element_factory_make(factoryName, nullptr);
    if (!el) {
        return false;
    }
    const GstStateChangeReturn ret = gst_element_set_state(el, GST_STATE_READY);
    bool ok = (ret != GST_STATE_CHANGE_FAILURE);
    if (ok && ret == GST_STATE_CHANGE_ASYNC) {
        GstState state = GST_STATE_NULL;
        const GstStateChangeReturn wret = gst_element_get_state(el, &state, nullptr, 500 * GST_MSECOND);
        ok = (wret != GST_STATE_CHANGE_FAILURE && state >= GST_STATE_READY);
    }
    gst_element_set_state(el, GST_STATE_NULL);
    gst_object_unref(el);
    return ok;
}

} // namespace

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

QString AirPlayWorker::detectBestH264Decoder(const QString &videoSink) {
    gst_init(nullptr, nullptr);

    if (canInitGstreamerElement("nvh264dec")) {
        qInfo() << "[decoder] Auto-selected nvh264dec max-display-delay=0";
        return QStringLiteral("nvh264dec max-display-delay=0");
    }

    const bool preferD3d12 = videoSink.contains("d3d12videosink", Qt::CaseInsensitive);
    const char *primaryDx = preferD3d12 ? "d3d12h264dec" : "d3d11h264dec";
    const char *secondaryDx = preferD3d12 ? "d3d11h264dec" : "d3d12h264dec";

    if (canInitGstreamerElement(primaryDx)) {
        qInfo() << "[decoder] Auto-selected" << primaryDx;
        return QString::fromLatin1(primaryDx);
    }
    if (canInitGstreamerElement(secondaryDx)) {
        qInfo() << "[decoder] Auto-selected" << secondaryDx;
        return QString::fromLatin1(secondaryDx);
    }
    qInfo() << "[decoder] Falling back to software avdec_h264";
    return QStringLiteral("avdec_h264");
}

} // namespace mirror
