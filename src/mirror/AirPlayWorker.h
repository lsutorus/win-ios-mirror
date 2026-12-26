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
