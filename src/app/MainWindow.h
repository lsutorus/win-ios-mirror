#pragma once

#include "mirror/LetterboxMapper.h"

#include <QMainWindow>
#include <QString>
#include <QSystemTrayIcon>
#include <memory>

class QAction;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QMenu;
class QPushButton;
class QToolBar;

namespace input {
class IInputInjector;
}

namespace mirror {
class AirPlayWorker;
}

namespace app {

class InputCaptureController;
class VideoViewport;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(const QString &serverName,
                        const QString &videoSink,
                        const QString &videoDecoder = {},
                        const QString &resolution = {},
                        bool mockInput = false,
                        QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;

private slots:
    void onWorkerStarted();
    void onWorkerStopped();
    void onWorkerError(const QString &message);
    void onGeometryInfoChanged(int videoW, int videoH, mirror::PhysicalRect activeClientPx);
    void onCaptureChanged(bool captured);
    void onToggleControlMode(bool checked);
    void onActiveAreaClicked();
    void onSendHome();
    void onSendSpotlight();
    void onVolumeDown();
    void onVolumeUp();
    void onSettingsChanged();
    void onRestartDiscovery();
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);
    void onQuit();

private:
    void setupToolbar();
    void setupTray();
    void startAirPlay();
    void stopAirPlay();
    void sendKeyTap(uint8_t modifiers, uint8_t usage);
    void sendConsumerTap(uint16_t usage);
    void updateStatusBar();
    void updateClipRectLive();
    void shutdownAll();
    void loadSettings();
    void saveSettings();

    QString m_serverName;
    QString m_videoSink;
    QString m_videoDecoder;
    QString m_activeDecoder;
    QString m_resolution;
    bool m_mockInput = false;

    VideoViewport *m_viewport = nullptr;
    QToolBar *m_toolbar = nullptr;
    QPushButton *m_controlBtn = nullptr;
    QDoubleSpinBox *m_sensSpin = nullptr;
    QCheckBox *m_naturalScrollCheck = nullptr;
    QCheckBox *m_winToCmdCheck = nullptr;

    QLabel *m_airplayLabel = nullptr;
    QLabel *m_bleLabel = nullptr;
    QLabel *m_hintLabel = nullptr;

    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;
    QAction *m_trayControlAction = nullptr;

    mirror::AirPlayWorker *m_worker = nullptr;
    std::unique_ptr<input::IInputInjector> m_injector;
    InputCaptureController *m_capture = nullptr;

    int m_lastVideoW = 0;
    int m_lastVideoH = 0;
    mirror::PhysicalRect m_lastActiveClient{};
    QString m_airplayState{"Initializing..."};
    QString m_bleState{"Starting BLE..."};
    bool m_bleConnected = false;
    bool m_shutdownDone = false;
};

} // namespace app
