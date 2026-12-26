#include "app/MainWindow.h"

#include "app/InputCaptureController.h"
#include "app/VideoViewport.h"
#include "input/HidReport.h"
#include "input/MockLogInjector.h"
#include "input/WinRtHogpInjector.h"
#include "mdns/MdnsManager.h"
#include "mirror/AirPlayWorker.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMoveEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QStringList>
#include <QTimer>
#include <QToolBar>

namespace app {
namespace {

QIcon makeAppIcon() {
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(QColor(28, 32, 42));
    p.setPen(QPen(QColor(96, 165, 250), 3));
    p.drawRoundedRect(14, 6, 36, 52, 8, 8);
    p.setBrush(QColor(96, 165, 250));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(26, 10, 12, 3, 1.5, 1.5);
    p.drawEllipse(29, 49, 6, 6);
    return QIcon(pm);
}

} // namespace

MainWindow::MainWindow(const QString &serverName,
                       const QString &videoSink,
                       const QString &videoDecoder,
                       const QString &resolution,
                       bool mockInput,
                       QWidget *parent)
    : QMainWindow(parent),
      m_serverName(serverName),
      m_videoSink(videoSink),
      m_videoDecoder(videoDecoder),
      m_resolution(resolution),
      m_mockInput(mockInput) {
    setWindowTitle(QString("win-ios-mirror (%1)").arg(m_serverName));
    setWindowIcon(makeAppIcon());
    resize(460, 920);

    m_viewport = new VideoViewport(this);
    setCentralWidget(m_viewport);

    setupToolbar();

    m_airplayLabel = new QLabel(this);
    m_bleLabel = new QLabel(this);
    m_hintLabel = new QLabel("Ctrl+Alt+Space: Toggle Control", this);
    statusBar()->addWidget(m_airplayLabel, 1);
    statusBar()->addPermanentWidget(m_bleLabel);
    statusBar()->addPermanentWidget(m_hintLabel);

    loadSettings();

    // Initialize input transport (primary: native WinRT BLE HOGP; optional --mock).
    if (m_mockInput) {
        m_injector = std::make_unique<input::MockLogInjector>();
    } else {
        m_injector = std::make_unique<input::WinRtHogpInjector>(false);
    }

    m_injector->setStatusCallback([this](bool connected, const std::string &text) {
        const QString qtext = QString::fromStdString(text);
        QMetaObject::invokeMethod(this, [this, connected, qtext]() {
            m_bleConnected = connected;
            m_bleState = qtext;
            updateStatusBar();
        }, Qt::QueuedConnection);
    });

    m_capture = new InputCaptureController(m_injector.get(), this);
    m_capture->setTargetHwnd(reinterpret_cast<void *>(winId()));

    connect(m_capture, &InputCaptureController::captureChanged, this, &MainWindow::onCaptureChanged);
    connect(m_viewport, &VideoViewport::geometryInfoChanged, this, &MainWindow::onGeometryInfoChanged);
    connect(m_viewport, &VideoViewport::activeAreaClicked, this, &MainWindow::onActiveAreaClicked);

    onSettingsChanged();
    if (!m_injector->start()) {
        m_bleState = QString::fromStdString(m_injector->statusText());
    }

    setupTray();

    // Ensure Bonjour Service is healthy before starting AirPlay.
    const auto mdnsState = mdns::MdnsManager::queryBonjourState();
    if (mdnsState == mdns::BonjourState::NotInstalled) {
        m_airplayState = "Bonjour not installed (click Restart Discovery)";
    } else if (mdnsState == mdns::BonjourState::Stopped) {
        m_airplayState = "Bonjour stopped (click Restart Discovery)";
    }

    startAirPlay();
    updateStatusBar();
}

MainWindow::~MainWindow() {
    shutdownAll();
}

void MainWindow::setupToolbar() {
    m_toolbar = addToolBar("Controls");
    m_toolbar->setMovable(false);
    m_toolbar->setFloatable(false);

    m_controlBtn = new QPushButton("Control OFF", this);
    m_controlBtn->setCheckable(true);
    m_controlBtn->setToolTip("Lock mouse & keyboard into the mirrored iPhone (Ctrl+Alt+Space)");
    connect(m_controlBtn, &QPushButton::toggled, this, &MainWindow::onToggleControlMode);
    m_toolbar->addWidget(m_controlBtn);

    m_toolbar->addSeparator();

    // Face ID iPhones ignore Consumer AC Home (0x0223); Cmd+H works reliably on all iPhones.
    auto *homeBtn = new QPushButton("Home", this);
    homeBtn->setToolTip("Go to Home Screen (Cmd+H)");
    connect(homeBtn, &QPushButton::clicked, this, &MainWindow::onSendHome);
    m_toolbar->addWidget(homeBtn);

    auto *spotBtn = new QPushButton("Search", this);
    spotBtn->setToolTip("Open Spotlight Search (Cmd+Space)");
    connect(spotBtn, &QPushButton::clicked, this, &MainWindow::onSendSpotlight);
    m_toolbar->addWidget(spotBtn);

    auto *volDownBtn = new QPushButton("Vol-", this);
    connect(volDownBtn, &QPushButton::clicked, this, &MainWindow::onVolumeDown);
    m_toolbar->addWidget(volDownBtn);

    auto *volUpBtn = new QPushButton("Vol+", this);
    connect(volUpBtn, &QPushButton::clicked, this, &MainWindow::onVolumeUp);
    m_toolbar->addWidget(volUpBtn);

    m_toolbar->addSeparator();

    auto *restartBtn = new QPushButton("Restart Discovery", this);
    restartBtn->setToolTip("Restart Bonjour Service (UAC prompt) and re-register AirPlay");
    connect(restartBtn, &QPushButton::clicked, this, &MainWindow::onRestartDiscovery);
    m_toolbar->addWidget(restartBtn);

    addToolBarBreak();
    auto *tuningBar = addToolBar("Input Tuning");
    tuningBar->setMovable(false);
    tuningBar->setFloatable(false);

    tuningBar->addWidget(new QLabel(" Sens: ", this));
    m_sensSpin = new QDoubleSpinBox(this);
    m_sensSpin->setRange(0.25, 4.0);
    m_sensSpin->setSingleStep(0.25);
    m_sensSpin->setDecimals(2);
    m_sensSpin->setValue(1.0);
    m_sensSpin->setToolTip("Mouse sensitivity multiplier for iOS AssistiveTouch");
    connect(m_sensSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MainWindow::onSettingsChanged);
    tuningBar->addWidget(m_sensSpin);

    tuningBar->addSeparator();

    m_naturalScrollCheck = new QCheckBox("NatScroll", this);
    m_naturalScrollCheck->setChecked(true);
    m_naturalScrollCheck->setToolTip("Invert scroll direction to match iOS natural scrolling");
    connect(m_naturalScrollCheck, &QCheckBox::toggled, this, &MainWindow::onSettingsChanged);
    tuningBar->addWidget(m_naturalScrollCheck);

    tuningBar->addSeparator();

    m_winToCmdCheck = new QCheckBox("Win→Cmd", this);
    m_winToCmdCheck->setChecked(true);
    m_winToCmdCheck->setToolTip("Checked: Win key = Cmd. Unchecked: Ctrl key = Cmd.");
    connect(m_winToCmdCheck, &QCheckBox::toggled, this, &MainWindow::onSettingsChanged);
    tuningBar->addWidget(m_winToCmdCheck);
}

void MainWindow::setupTray() {
    m_tray = new QSystemTrayIcon(windowIcon(), this);
    m_tray->setToolTip("win-ios-mirror");

    m_trayMenu = new QMenu(this);
    m_trayMenu->addAction("Show Window", this, [this]() {
        showNormal();
        raise();
        activateWindow();
    });
    m_trayControlAction = m_trayMenu->addAction("Control Mode", this, [this]() {
        m_controlBtn->toggle();
    });
    m_trayControlAction->setCheckable(true);
    m_trayMenu->addAction("Restart Discovery", this, &MainWindow::onRestartDiscovery);
    m_trayMenu->addSeparator();
    m_trayMenu->addAction("Quit", this, &MainWindow::onQuit);

    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, &MainWindow::onTrayActivated);
    m_tray->show();
}

void MainWindow::startAirPlay() {
    if (m_worker) {
        return;
    }
    m_worker = new mirror::AirPlayWorker(this);
    connect(m_worker, &mirror::AirPlayWorker::started, this, &MainWindow::onWorkerStarted);
    connect(m_worker, &mirror::AirPlayWorker::stopped, this, &MainWindow::onWorkerStopped);
    connect(m_worker, &mirror::AirPlayWorker::errorOccurred, this, &MainWindow::onWorkerError);
    connect(m_worker, &mirror::AirPlayWorker::videoSizeChanged,
            m_viewport, &VideoViewport::setVideoSize, Qt::QueuedConnection);

    // Grab native HWND on the Qt UI thread before starting AirPlayWorker.
    m_worker->setVideoHwnd(m_viewport->nativeHwnd());
    QStringList args;
    args << "-n" << m_serverName
         << "-nh"
         << "-vsync" << "no"
         << "-fps" << "60"
         << "-vs" << m_videoSink;
    if (!m_resolution.isEmpty()) {
        args << "-s" << m_resolution;
    }
    if (!m_videoDecoder.isEmpty()) {
        m_activeDecoder = m_videoDecoder;
    } else {
        m_activeDecoder = mirror::AirPlayWorker::detectBestH264Decoder(m_videoSink);
    }
    args << "-vd" << m_activeDecoder;
    if (m_videoSink == "d3d11videosink") {
        args << "-vc" << "d3d11convert";
    } else if (m_videoSink == "d3d12videosink") {
        args << "-vc" << "d3d12convert";
    }
    m_worker->setArgs(args);
    m_worker->start();
}

void MainWindow::stopAirPlay() {
    if (!m_worker) {
        return;
    }
    m_worker->stopAirplay();
    m_worker->wait(5000);
    m_worker->deleteLater();
    m_worker = nullptr;
}

void MainWindow::shutdownAll() {
    if (m_shutdownDone) {
        return;
    }
    m_shutdownDone = true;
    saveSettings();

    if (m_capture) {
        m_capture->setCaptured(false);
    }
    // Stop GStreamer/libuxplay pipeline cleanly before Qt destroys the HWND.
    stopAirPlay();
    if (m_injector) {
        m_injector->stop();
    }
    if (m_tray) {
        m_tray->hide();
    }
}

void MainWindow::closeEvent(QCloseEvent *event) {
    shutdownAll();
    QMainWindow::closeEvent(event);
}

void MainWindow::moveEvent(QMoveEvent *event) {
    QMainWindow::moveEvent(event);
    updateClipRectLive();
}

void MainWindow::changeEvent(QEvent *event) {
    if (event->type() == QEvent::ActivationChange && !isActiveWindow() && m_capture && m_capture->isCaptured()) {
        m_capture->setCaptured(false);
    } else if (event->type() == QEvent::WindowStateChange && isMinimized() && m_capture && m_capture->isCaptured()) {
        m_capture->setCaptured(false);
    }
    QMainWindow::changeEvent(event);
}

bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result) {
    if (eventType == "windows_generic_MSG" && m_capture && m_capture->handleNativeMessage(message)) {
        if (result) *result = 0;
        return true;
    }
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::onWorkerStarted() {
    if (m_activeDecoder.isEmpty()) {
        m_airplayState = QString("AirPlay '%1' ready").arg(m_serverName);
    } else {
        m_airplayState = QString("AirPlay '%1' ready [%2]").arg(m_serverName, m_activeDecoder);
    }
    updateStatusBar();
}

void MainWindow::onWorkerStopped() {
    if (!m_shutdownDone) {
        m_airplayState = "AirPlay stopped";
        updateStatusBar();
    }
}

void MainWindow::onWorkerError(const QString &message) {
    m_airplayState = QString("AirPlay error: %1").arg(message);
    updateStatusBar();
}

void MainWindow::onGeometryInfoChanged(int videoW, int videoH, mirror::PhysicalRect activeClientPx) {
    m_lastVideoW = videoW;
    m_lastVideoH = videoH;
    m_lastActiveClient = activeClientPx;
    updateClipRectLive();
    updateStatusBar();
}

void MainWindow::updateClipRectLive() {
    if (m_capture && m_capture->isCaptured() && m_viewport) {
        m_capture->updateClipRect(m_viewport->activeRectScreenPx());
    }
}

void MainWindow::onToggleControlMode(bool checked) {
    if (!m_capture || !m_viewport) {
        return;
    }
    if (checked) {
        activateWindow();
        m_viewport->setFocus();
        const auto rect = m_viewport->activeRectScreenPx();
        if (!m_capture->setCaptured(true, rect)) {
            m_controlBtn->setChecked(false);
        }
    } else {
        m_capture->setCaptured(false);
    }
}

void MainWindow::onActiveAreaClicked() {
    if (m_capture && !m_capture->isCaptured()) {
        m_controlBtn->setChecked(true);
    }
}

void MainWindow::onCaptureChanged(bool captured) {
    if (m_viewport) {
        m_viewport->setCaptureCursorHidden(captured);
    }
    if (m_controlBtn) {
        m_controlBtn->blockSignals(true);
        m_controlBtn->setChecked(captured);
        m_controlBtn->setText(captured ? "Control ON" : "Control OFF");
        m_controlBtn->blockSignals(false);
    }
    if (m_trayControlAction) {
        m_trayControlAction->blockSignals(true);
        m_trayControlAction->setChecked(captured);
        m_trayControlAction->blockSignals(false);
    }
    m_hintLabel->setText(captured ? "CAPTURED — Ctrl+Alt+Space to release" : "Ctrl+Alt+Space: Toggle Control");
}

void MainWindow::sendKeyTap(uint8_t modifiers, uint8_t usage) {
    if (!m_injector) return;
    input::KeyboardReport down{};
    down.modifiers = modifiers;
    down.keys[0] = usage;
    m_injector->sendKeyboardReport(down);
    QTimer::singleShot(35, this, [this]() {
        if (m_injector) {
            m_injector->sendKeyboardReport({});
        }
    });
}

void MainWindow::sendConsumerTap(uint16_t usage) {
    if (!m_injector) return;
    m_injector->sendConsumerReport({usage});
    QTimer::singleShot(60, this, [this]() {
        if (m_injector) {
            m_injector->sendConsumerReport({input::kConsumerNone});
        }
    });
}

void MainWindow::onSendHome() {
    // Cmd+H works reliably as Home on Face ID iPhones (including iPhone 18 Pro).
    sendKeyTap(input::kModLGui, 0x0B); // HID 'H'
}

void MainWindow::onSendSpotlight() {
    sendKeyTap(input::kModLGui, 0x2C); // HID Space
}

void MainWindow::onVolumeDown() {
    sendConsumerTap(input::kConsumerVolumeDown);
}

void MainWindow::onVolumeUp() {
    sendConsumerTap(input::kConsumerVolumeUp);
}

void MainWindow::onSettingsChanged() {
    if (!m_injector || !m_sensSpin || !m_naturalScrollCheck || !m_winToCmdCheck) {
        return;
    }
    input::InputSettings s = m_injector->settings();
    s.mouseSensitivity = m_sensSpin->value();
    s.naturalScroll = m_naturalScrollCheck->isChecked();
    s.winToCmdMapping = m_winToCmdCheck->isChecked();
    s.mouseCoalesceHz = 90;
    m_injector->setSettings(s);
}

void MainWindow::onRestartDiscovery() {
    if (m_capture && m_capture->isCaptured()) {
        m_capture->setCaptured(false);
    }

    m_airplayState = "Restarting discovery...";
    updateStatusBar();

    stopAirPlay();

    const auto state = mdns::MdnsManager::queryBonjourState();
    mdns::MdnsResult res;
    if (state == mdns::BonjourState::NotInstalled) {
        res = mdns::MdnsManager::installBundledResponderElevated(QApplication::applicationDirPath());
    } else {
        res = mdns::MdnsManager::restartBonjourServiceElevated();
    }

    if (!res.ok) {
        if (res.cancelled) {
            m_airplayState = "Restart cancelled (UAC declined)";
        } else {
            m_airplayState = QString("mDNS: %1").arg(res.message);
        }
    } else {
        m_airplayState = res.message;
    }

    startAirPlay();
    updateStatusBar();
}

void MainWindow::onTrayActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        if (isVisible()) {
            hide();
        } else {
            showNormal();
            raise();
            activateWindow();
        }
    }
}

void MainWindow::onQuit() {
    shutdownAll();
    QApplication::quit();
}

void MainWindow::updateStatusBar() {
    if (m_lastVideoW > 0 && m_lastVideoH > 0) {
        m_airplayLabel->setText(
            QString("%1 | %2x%3 | rect %4,%5 %6x%7")
                .arg(m_airplayState)
                .arg(m_lastVideoW)
                .arg(m_lastVideoH)
                .arg(m_lastActiveClient.x)
                .arg(m_lastActiveClient.y)
                .arg(m_lastActiveClient.width)
                .arg(m_lastActiveClient.height));
    } else {
        m_airplayLabel->setText(m_airplayState);
    }
    m_bleLabel->setText(QString("%1 %2").arg(m_bleConnected ? "●" : "○", m_bleState));
}

void MainWindow::loadSettings() {
    QSettings settings("lsutorus", "win-ios-mirror");
    m_sensSpin->setValue(settings.value("input/sensitivity", 1.0).toDouble());
    m_naturalScrollCheck->setChecked(settings.value("input/naturalScroll", true).toBool());
    m_winToCmdCheck->setChecked(settings.value("input/winToCmd", true).toBool());
}

void MainWindow::saveSettings() {
    QSettings settings("lsutorus", "win-ios-mirror");
    if (m_sensSpin) settings.setValue("input/sensitivity", m_sensSpin->value());
    if (m_naturalScrollCheck) settings.setValue("input/naturalScroll", m_naturalScrollCheck->isChecked());
    if (m_winToCmdCheck) settings.setValue("input/winToCmd", m_winToCmdCheck->isChecked());
}

} // namespace app
