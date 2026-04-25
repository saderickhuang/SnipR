#pragma once

#include <windows.h>

#include <chrono>

namespace snipr::ui {

class RecordingStatusOverlay {
 public:
  RecordingStatusOverlay() = default;

  RecordingStatusOverlay(const RecordingStatusOverlay&) = delete;
  RecordingStatusOverlay& operator=(const RecordingStatusOverlay&) = delete;

  bool Show(HINSTANCE instance, HWND owner, UINT stop_message);
  void Shutdown();

 private:
  static constexpr wchar_t kWindowClassName[] = L"SnipR.RecordingStatusOverlay";
  static constexpr UINT_PTR kBlinkTimerId = 1;
  static constexpr UINT_PTR kElapsedTimerId = 2;

  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                     LPARAM lparam);

  bool RegisterWindowClass(HINSTANCE instance);
  void Paint(HDC hdc) const;
  void UpdateWindowText();

  HWND window_{};
  HWND owner_{};
  HINSTANCE instance_{};
  ATOM window_class_{};
  UINT stop_message_{};
  bool indicator_visible_{true};
  std::chrono::steady_clock::time_point started_at_{};
};

}  // namespace snipr::ui
