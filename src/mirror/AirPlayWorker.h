#pragma once

#include <QStringList>
#include <QThread>

#include <atomic>

namespace mirror {

class AirPlayWorker : public QThread {
    Q_OBJECT

public:
    explicit AirPlayWorker(QObject *parent = nullptr);
    ~AirPlayWorker() override;

    // Must be called on the UI thread with the target native HWND before start().
    void setVideoHwnd(void *hwnd);
    void setArgs(const QStringList &args);

    void stopAirplay();
    static void exposeVideo();

    // Probes GStreamer decoders at runtime (transitioning each candidate to READY)
    // and returns the lowest-latency usable H.264 decoder pipeline string for videoSink:
    //   nvh264dec max-display-delay=0 -> d3d11h264dec / d3d12h264dec (matching sink) -> avdec_h264
    static QString detectBestH264Decoder(const QString &videoSink);

signals:
    void started();
    void stopped();
    void videoSizeChanged(int width, int height);
    void errorOccurred(const QString &message);

protected:
    void run() override;

private:
    static void onVideoSizeFromGst(int width, int height, void *userData);

    void *m_hwnd = nullptr;
    QStringList m_args;
    std::atomic_bool m_stopping{false};
};

} // namespace mirror
