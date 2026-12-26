#include "app/MainWindow.h"

#include "app/VideoViewport.h"
#include "mirror/AirPlayWorker.h"

#include <QCloseEvent>
#include <QLabel>
#include <QStatusBar>
#include <QStringList>

namespace app {

MainWindow::MainWindow(const QString &serverName, const QString &videoSink, QWidget *parent)
    : QMainWindow(parent),
      m_serverName(serverName),
      m_videoSink(videoSink) {
    setWindowTitle(QString("win-ios-mirror (%1)").arg(m_serverName));
    resize(460, 900);

    m_viewport = new VideoViewport(this);
    setCentralWidget(m_viewport);

    m_statusLabel = new QLabel("Initializing AirPlay...", this);
    statusBar()->addPermanentWidget(m_statusLabel, 1);

    m_worker = new mirror::AirPlayWorker(this);
    connect(m_worker, &mirror::AirPlayWorker::started, this, &MainWindow::onWorkerStarted);
    connect(m_worker, &mirror::AirPlayWorker::stopped, this, &MainWindow::onWorkerStopped);
    connect(m_worker, &mirror::AirPlayWorker::errorOccurred, this, &MainWindow::onWorkerError);
    connect(m_worker, &mirror::AirPlayWorker::videoSizeChanged,
            m_viewport, &VideoViewport::setVideoSize, Qt::QueuedConnection);
    connect(m_viewport, &VideoViewport::geometryInfoChanged,
            this, &MainWindow::onGeometryInfoChanged);

    // Grab the native HWND on the Qt UI thread before starting AirPlayWorker.
    void *hwnd = m_viewport->nativeHwnd();
    m_worker->setVideoHwnd(hwnd);

    QStringList args;
    args << "-n" << m_serverName
         << "-nh"
         << "-vs" << m_videoSink;
    m_worker->setArgs(args);
    m_worker->start();
}

MainWindow::~MainWindow() {
    shutdownMirror();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    // Stop the GStreamer/libuxplay pipeline cleanly before Qt destroys the HWND.
    shutdownMirror();
    QMainWindow::closeEvent(event);
}

void MainWindow::shutdownMirror() {
    if (m_shutdownDone) {
        return;
    }
    m_shutdownDone = true;
    if (m_worker) {
        m_worker->stopAirplay();
        m_worker->wait(5000);
    }
}

void MainWindow::onWorkerStarted() {
    m_statusLabel->setText(
        QString("AirPlay ready as '%1' (sink: %2) — Screen Mirror from iPhone").arg(m_serverName, m_videoSink));
}

void MainWindow::onWorkerStopped() {
    if (!m_shutdownDone) {
        m_statusLabel->setText("AirPlay stopped.");
    }
}

void MainWindow::onWorkerError(const QString &message) {
    m_statusLabel->setText(QString("Error: %1").arg(message));
}

void MainWindow::onGeometryInfoChanged(int videoW, int videoH, mirror::PhysicalRect activeClientPx) {
    if (videoW <= 0 || videoH <= 0) {
        return;
    }
    m_statusLabel->setText(
        QString("AirPlay '%1' | Video: %2x%3 | Active (phys px): %4,%5 %6x%7")
            .arg(m_serverName)
            .arg(videoW)
            .arg(videoH)
            .arg(activeClientPx.x)
            .arg(activeClientPx.y)
            .arg(activeClientPx.width)
            .arg(activeClientPx.height));
}

} // namespace app
