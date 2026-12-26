cmake_minimum_required(VERSION 3.16)
project(win-ios-mirror LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 COMPONENTS Core Widgets REQUIRED)

# Build forked libuxplay (UxPlay v1.73.7 + GstVideoOverlay embed hook) as a static library.
add_subdirectory(third_party/libuxplay)

# Transport-agnostic composite HID input library (no Qt dependency).
add_library(wim_input STATIC
    src/input/HidReport.h
    src/input/HidReport.cpp
    src/input/IInputInjector.h
    src/input/MockLogInjector.h
    src/input/MockLogInjector.cpp
    src/input/SerialHidInjector.h
    src/input/SerialHidInjector.cpp
    src/input/WinRtHogpInjector.h
    src/input/WinRtHogpInjector.cpp
)

target_include_directories(wim_input PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_compile_features(wim_input PUBLIC cxx_std_20)
target_link_libraries(wim_input PUBLIC runtimeobject)

# Main Qt6 desktop application (AirPlay mirroring + Control Mode + BLE HID + Bonjour manager).
add_executable(win-ios-mirror WIN32
    src/app/main.cpp
    src/app/MainWindow.h
    src/app/MainWindow.cpp
    src/app/VideoViewport.h
    src/app/VideoViewport.cpp
    src/app/InputCaptureController.h
    src/app/InputCaptureController.cpp
    src/mirror/AirPlayWorker.h
    src/mirror/AirPlayWorker.cpp
    src/mirror/LetterboxMapper.h
    src/mirror/LetterboxMapper.cpp
    src/mdns/MdnsManager.h
    src/mdns/MdnsManager.cpp
)

target_include_directories(win-ios-mirror PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/third_party/libuxplay
)

target_link_libraries(win-ios-mirror PRIVATE
    Qt6::Core
    Qt6::Widgets
    uxplay
    wim_input
    advapi32
    shell32
    user32
)

# Standalone Milestone 3 console spike for testing composite Mouse + Keyboard + Consumer Control.
add_executable(hid-input-spike
    tools/input-spike/main.cpp
)
target_link_libraries(hid-input-spike PRIVATE wim_input)
