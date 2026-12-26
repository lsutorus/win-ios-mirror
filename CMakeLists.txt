cmake_minimum_required(VERSION 3.16)
project(win-ios-mirror LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 COMPONENTS Core Widgets REQUIRED)

# Build forked libuxplay (UxPlay v1.73.7 + GstVideoOverlay embed hook) as a static library.
add_subdirectory(third_party/libuxplay)

add_executable(win-ios-mirror WIN32
    src/app/main.cpp
    src/app/MainWindow.h
    src/app/MainWindow.cpp
    src/app/VideoViewport.h
    src/app/VideoViewport.cpp
    src/mirror/AirPlayWorker.h
    src/mirror/AirPlayWorker.cpp
    src/mirror/LetterboxMapper.h
    src/mirror/LetterboxMapper.cpp
)

target_include_directories(win-ios-mirror PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/third_party/libuxplay
)

target_link_libraries(win-ios-mirror PRIVATE
    Qt6::Core
    Qt6::Widgets
    uxplay
    user32
)
