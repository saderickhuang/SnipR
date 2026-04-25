#include "ui/RecordingRegionOverlay.h"

#include <string>

namespace snipr::ui {
namespace {

constexpr int kBorderThickness = 2;

RECT MakeLocalRect(const RECT& region) {
  return RECT{0, 0, region.right - region.left, region.bottom - region.top};
}

HRGN BuildBorderRegion(const RECT& region) {
  const int width = region.right - region.left;
  const int height = region.bottom - region.top;
  HRGN outer = CreateRectRgn(0, 0, width, height);
  if (width <= kBorderThickness * 2 || height <= kBorderThickness * 2) {
    return outer;
  }

  HRGN inner = CreateRectRgn(kBorderThickness, kBorderThickness,
                             width - kBorderThickness, height - kBorderThickness);
  CombineRgn(outer, outer, inner, RGN_DIFF);
  DeleteObject(inner);
  return outer;
}

LONG PointX(const LPARAM value) {
  return static_cast<LONG>(static_cast<short>(LOWORD(value)));
}

LONG PointY(const LPARAM value) {
  return static_cast<LONG>(static_cast<short>(HIWORD(value)));
}

}  // namespace

bool RecordingRegionOverlay::Show(HINSTANCE instance, HWND owner, const RECT& region,
                                  const UINT moved_message) {
  Shutdown();

  instance_ = instance;
  owner_ = owner;
  moved_message_ = moved_message;
  region_ = region;
  dragging_ = false;

  if (!RegisterWindowClass(instance_)) {
    return false;
  }

  window_ = CreateWindowExW(
      WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
      kWindowClassName,
      L"SnipR Recording Region", WS_POPUP, region.left, region.top,
      region.right - region.left, region.bottom - region.top, nullptr, nullptr,
      instance_, this);
  if (window_ == nullptr) {
    return false;
  }

  SetWindowRgn(window_, BuildBorderRegion(region_), TRUE);
  SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
  SetWindowDisplayAffinity(window_, WDA_EXCLUDEFROMCAPTURE);
  ShowWindow(window_, SW_SHOWNOACTIVATE);
  UpdateWindow(window_);
  return true;
}

void RecordingRegionOverlay::UpdateRegion(const RECT& region) {
  region_ = region;
  if (window_ == nullptr) {
    return;
  }

  SetWindowPos(window_, HWND_TOPMOST, region.left, region.top,
               region.right - region.left, region.bottom - region.top,
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
  SetWindowRgn(window_, BuildBorderRegion(region_), TRUE);
  InvalidateRect(window_, nullptr, TRUE);
}

void RecordingRegionOverlay::Shutdown() {
  if (window_ != nullptr) {
    DestroyWindow(window_);
    window_ = nullptr;
  }
}

bool RecordingRegionOverlay::RegisterWindowClass(HINSTANCE instance) {
  if (window_class_ != 0) {
    return true;
  }

  WNDCLASSEXW window_class{};
  window_class.cbSize = sizeof(window_class);
  window_class.style = CS_HREDRAW | CS_VREDRAW;
  window_class.hInstance = instance;
  window_class.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
  window_class.hbrBackground = nullptr;
  window_class.lpfnWndProc = &RecordingRegionOverlay::WindowProc;
  window_class.lpszClassName = kWindowClassName;

  window_class_ = RegisterClassExW(&window_class);
  return window_class_ != 0;
}

void RecordingRegionOverlay::Paint(HDC hdc) const {
  RECT client_rect = MakeLocalRect(region_);
  HPEN border_pen = CreatePen(PS_SOLID, kBorderThickness, RGB(255, 59, 48));
  HGDIOBJ old_pen = SelectObject(hdc, border_pen);
  HGDIOBJ old_brush = SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));
  Rectangle(hdc, client_rect.left, client_rect.top, client_rect.right,
            client_rect.bottom);
  SelectObject(hdc, old_brush);
  SelectObject(hdc, old_pen);
  DeleteObject(border_pen);
}

void RecordingRegionOverlay::CommitDrag() {
  auto* moved_region = new RECT(region_);
  PostMessageW(owner_, moved_message_, 0, reinterpret_cast<LPARAM>(moved_region));
}

LRESULT CALLBACK RecordingRegionOverlay::WindowProc(HWND hwnd, UINT message,
                                                    WPARAM wparam,
                                                    LPARAM lparam) {
  RecordingRegionOverlay* overlay =
      reinterpret_cast<RecordingRegionOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

  if (message == WM_NCCREATE) {
    auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(lparam);
    overlay = static_cast<RecordingRegionOverlay*>(create_struct->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(overlay));
    return TRUE;
  }

  if (overlay == nullptr) {
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  switch (message) {
    case WM_CREATE:
      overlay->window_ = hwnd;
      return 0;
    case WM_LBUTTONDOWN: {
      SetCapture(hwnd);
      overlay->dragging_ = true;
      POINT cursor{PointX(lparam), PointY(lparam)};
      ClientToScreen(hwnd, &cursor);
      overlay->drag_anchor_screen_ = cursor;
      overlay->drag_origin_region_ = overlay->region_;
      return 0;
    }
    case WM_MOUSEMOVE:
      if (overlay->dragging_) {
        POINT cursor{};
        GetCursorPos(&cursor);
        const LONG delta_x = cursor.x - overlay->drag_anchor_screen_.x;
        const LONG delta_y = cursor.y - overlay->drag_anchor_screen_.y;
        RECT moved = overlay->drag_origin_region_;
        OffsetRect(&moved, delta_x, delta_y);
        overlay->UpdateRegion(moved);
      }
      return 0;
    case WM_LBUTTONUP:
      if (overlay->dragging_) {
        overlay->dragging_ = false;
        ReleaseCapture();
        overlay->CommitDrag();
      }
      return 0;
    case WM_ERASEBKGND:
      return TRUE;
    case WM_PAINT: {
      PAINTSTRUCT paint_struct{};
      HDC hdc = BeginPaint(hwnd, &paint_struct);
      overlay->Paint(hdc);
      EndPaint(hwnd, &paint_struct);
      return 0;
    }
    case WM_DESTROY:
      if (overlay->window_ == hwnd) {
        overlay->window_ = nullptr;
      }
      return 0;
    default:
      return DefWindowProcW(hwnd, message, wparam, lparam);
  }
}

}  // namespace snipr::ui
