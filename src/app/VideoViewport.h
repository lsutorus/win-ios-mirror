#pragma once

#include "mirror/LetterboxMapper.h"

#include <QWidget>

namespace app {

// Dedicated native child widget that hosts GStreamer's d3d11/d3d12 video overlay.
// Uses WA_NativeWindow + WA_PaintOnScreen + WA_OpaquePaintEvent with paintEngine() == nullptr
// so Qt's backing store never flickers over the Direct3D swapchain.
class VideoViewport : public QWidget {
    Q_OBJECT

public:
    explicit VideoViewport(QWidget *parent = nullptr);

    // Call on the Qt UI thread before starting AirPlayWorker.
    void *nativeHwnd();

    // Active letterboxed video rectangle in physical screen pixels (used directly by ClipCursor).
    mirror::PhysicalRect activeRectScreenPx() const;
    // Active letterboxed video rectangle in physical client pixels.
    mirror::PhysicalRect activeRectClientPx() const;

    void setCaptureCursorHidden(bool hidden);

    int videoWidth() const { return m_videoWidth; }
    int videoHeight() const { return m_videoHeight; }

public slots:
    void setVideoSize(int width, int height);

signals:
    void geometryInfoChanged(int videoW, int videoH, mirror::PhysicalRect activeClientPx);
    void activeAreaClicked();

protected:
    QPaintEngine *paintEngine() const override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    void emitGeometryInfo();

    int m_videoWidth = 0;
    int m_videoHeight = 0;
};

} // namespace app
