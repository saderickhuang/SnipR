cmake_minimum_required(VERSION 3.24)

project(SnipR VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(SnipR WIN32
  src/main.cpp
  src/app/App.cpp
  src/capture/audio/WasapiCapture.cpp
  src/capture/video/DesktopDuplicationSession.cpp
  src/config/AppConfig.cpp
  src/encoding/Mp4SinkWriter.cpp
  src/recording/RecordingSession.cpp
  src/recording/RecordingState.cpp
  src/platform/Logger.cpp
  src/ui/RecordingRegionOverlay.cpp
  src/ui/RecordingStatusOverlay.cpp
  src/ui/SelectionOverlay.cpp
  src/ui/TrayIcon.cpp
)

target_include_directories(SnipR PRIVATE src)

target_compile_definitions(SnipR PRIVATE
  UNICODE
  _UNICODE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

if(MSVC)
  target_compile_options(SnipR PRIVATE /W4 /permissive- /EHsc)
endif()

target_link_libraries(SnipR PRIVATE
  d3d11
  dxgi
  gdi32
  mf
  mfplat
  mfreadwrite
  mmdevapi
  msimg32
  mfuuid
  ole32
  shell32
  user32
)
