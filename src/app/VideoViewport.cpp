#include "app/VideoViewport.h"

#include "mirror/AirPlayWorker.h"

#include <QMouseEvent>
#include <QResizeEvent>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace app {

VideoViewport::VideoViewport(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_NativeWindow, true);
    setAttribute(Qt::WA_PaintOnScreen, true);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(320, 240);
    setStyleSheet("background-color: black;");
}

QPaintEngine *VideoViewport::paintEngine() const {
    return nullptr;
}

void *VideoViewport::nativeHwnd() {
    // Forces native HWND creation on the UI thread before handing it to GStreamer.
    return reinterpret_cast<void *>(winId());
}

mirror::PhysicalRect VideoViewport::activeRectClientPx() const {
    if (!internalWinId()) {
        return {};
    }
    HWND hwnd = reinterpret_cast<HWND>(internalWinId());
    RECT rc{};
    if (!GetClientRect(hwnd, &rc)) {
        return {};
    }
    const int clientW = rc.right - rc.left;
    const int clientH = rc.bottom - rc.top;
    return mirror::LetterboxMapper::computeActiveRect(clientW, clientH, m_videoWidth, m_videoHeight);
}

mirror::PhysicalRect VideoViewport::activeRectScreenPx() const {
    if (!internalWinId()) {
        return {};
    }
    const auto client = activeRectClientPx();
    if (!client.isValid()) {
        return {};
    }
    HWND hwnd = reinterpret_cast<HWND>(internalWinId());
    POINT pt{client.x, client.y};
    if (!ClientToScreen(hwnd, &pt)) {
        return {};
    }
    return {pt.x, pt.y, client.width, client.height};
}

void VideoViewport::setCaptureCursorHidden(bool hidden) {
    if (hidden) {
        setCursor(Qt::BlankCursor);
    } else {
        unsetCursor();
    }
}

void VideoViewport::setVideoSize(int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    if (m_videoWidth == width && m_videoHeight == height) {
        return;
    }
    m_videoWidth = width;
    m_videoHeight = height;
    emitGeometryInfo();
}

void VideoViewport::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    mirror::AirPlayWorker::exposeVideo();
    emitGeometryInfo();
}

void VideoViewport::paintEvent(QPaintEvent * /*event*/) {
    mirror::AirPlayWorker::exposeVideo();
}

void VideoViewport::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        emit activeAreaClicked();
    }
    QWidget::mousePressEvent(event);
}

void VideoViewport::emitGeometryInfo() {
    emit geometryInfoChanged(m_videoWidth, m_videoHeight, activeRectClientPx());
}

} // namespace app
