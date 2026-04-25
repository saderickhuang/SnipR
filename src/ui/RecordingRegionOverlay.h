#pragma once

#include <windows.h>

namespace snipr::ui {

class RecordingRegionOverlay {
 public:
  RecordingRegionOverlay() = default;

  RecordingRegionOverlay(const RecordingRegionOverlay&) = delete;
  RecordingRegionOverlay& operator=(const RecordingRegionOverlay&) = delete;

  bool Show(HINSTANCE instance, HWND owner, const RECT& region,
            UINT moved_message);
  void UpdateRegion(const RECT& region);
  void Shutdown();

 private:
  static constexpr wchar_t kWindowClassName[] = L"SnipR.RecordingRegionOverlay";

  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                     LPARAM lparam);

  bool RegisterWindowClass(HINSTANCE instance);
  void Paint(HDC hdc) const;
  void CommitDrag();

  HWND window_{};
  HWND owner_{};
  HINSTANCE instance_{};
  ATOM window_class_{};
  UINT moved_message_{};
  RECT region_{};
  POINT drag_anchor_screen_{};
  RECT drag_origin_region_{};
  bool dragging_{false};
};

}  // namespace snipr::ui
