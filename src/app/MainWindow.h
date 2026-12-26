#pragma once

#include "mirror/LetterboxMapper.h"

#include <QMainWindow>
#include <QString>

class QLabel;

namespace mirror {
class AirPlayWorker;
}

namespace app {

class VideoViewport;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const QString &serverName, const QString &videoSink, QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onWorkerStarted();
    void onWorkerStopped();
    void onWorkerError(const QString &message);
    void onGeometryInfoChanged(int videoW, int videoH, mirror::PhysicalRect activeClientPx);

private:
    void shutdownMirror();

    QString m_serverName;
    QString m_videoSink;
    VideoViewport *m_viewport = nullptr;
    QLabel *m_statusLabel = nullptr;
    mirror::AirPlayWorker *m_worker = nullptr;
    bool m_shutdownDone = false;
};

} // namespace app
