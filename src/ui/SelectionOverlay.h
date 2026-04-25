#pragma once

#include "capture/video/DesktopDuplicationSession.h"

#include <windows.h>

namespace snipr::ui {

class SelectionOverlay {
 public:
  SelectionOverlay() = default;

  SelectionOverlay(const SelectionOverlay&) = delete;
  SelectionOverlay& operator=(const SelectionOverlay&) = delete;

  bool Show(HINSTANCE instance, HWND owner,
            const capture::video::OutputInfo& output_info,
            UINT completed_message, UINT canceled_message);
  void Shutdown();

 private:
  static constexpr wchar_t kWindowClassName[] = L"SnipR.SelectionOverlay";

  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                     LPARAM lparam);

  bool RegisterWindowClass(HINSTANCE instance);
  bool CaptureDesktopSnapshot();
  void UpdateHoveredWindow(POINT screen_point);
  bool TryGetSelectableWindowRect(HWND window, RECT* rect) const;
  void ReleaseDesktopSnapshot();
  void InvalidateSelectionRect();
  void NormalizeSelection();
  void CompleteSelection();
  void CancelSelection();
  void Paint(HDC hdc) const;

  HWND window_{};
  HWND owner_{};
  HINSTANCE instance_{};
  ATOM window_class_{};
  UINT completed_message_{};
  UINT canceled_message_{};
  RECT bounds_{};
  RECT selection_rect_{};
  RECT hovered_window_rect_{};
  POINT drag_start_{};
  bool mouse_down_{false};
  bool dragging_{false};
  HBITMAP desktop_snapshot_{};
};

}  // namespace snipr::ui
