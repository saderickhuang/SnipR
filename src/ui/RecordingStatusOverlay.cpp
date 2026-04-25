#include "ui/RecordingStatusOverlay.h"

#include <string>

namespace snipr::ui {
namespace {

constexpr int kWindowWidth = 180;
constexpr int kWindowHeight = 48;
constexpr int kWindowMargin = 24;

std::wstring BuildElapsedText(
    const std::chrono::steady_clock::time_point started_at) {
  const auto elapsed = std::chrono::steady_clock::now() - started_at;
  const auto elapsed_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
  const auto hours = elapsed_seconds / 3600;
  const auto minutes = (elapsed_seconds % 3600) / 60;
  const auto seconds = elapsed_seconds % 60;

  wchar_t buffer[32]{};
  swprintf_s(buffer, L"%02lld:%02lld:%02lld", hours, minutes, seconds);
  return buffer;
}

RECT GetOverlayBounds() {
  const int screen_width = GetSystemMetrics(SM_CXSCREEN);
  return RECT{screen_width - kWindowWidth - kWindowMargin, kWindowMargin,
              screen_width - kWindowMargin, kWindowMargin + kWindowHeight};
}

}  // namespace

bool RecordingStatusOverlay::Show(HINSTANCE instance, HWND owner,
                                  const UINT stop_message) {
  Shutdown();

  instance_ = instance;
  owner_ = owner;
  stop_message_ = stop_message;
  indicator_visible_ = true;
  started_at_ = std::chrono::steady_clock::now();

  if (!RegisterWindowClass(instance_)) {
    return false;
  }

  const RECT bounds = GetOverlayBounds();
  window_ = CreateWindowExW(
      WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, kWindowClassName,
      L"SnipR Recording", WS_POPUP, bounds.left, bounds.top,
      bounds.right - bounds.left, bounds.bottom - bounds.top, nullptr, nullptr,
      instance_, this);
  if (window_ == nullptr) {
    return false;
  }

  SetLayeredWindowAttributes(window_, 0, 230, LWA_ALPHA);
  ShowWindow(window_, SW_SHOWNOACTIVATE);
  UpdateWindow(window_);
  SetTimer(window_, kBlinkTimerId, 500, nullptr);
  SetTimer(window_, kElapsedTimerId, 1000, nullptr);
  return true;
}

void RecordingStatusOverlay::Shutdown() {
  if (window_ != nullptr) {
    KillTimer(window_, kBlinkTimerId);
    KillTimer(window_, kElapsedTimerId);
    DestroyWindow(window_);
    window_ = nullptr;
  }
}

bool RecordingStatusOverlay::RegisterWindowClass(HINSTANCE instance) {
  if (window_class_ != 0) {
    return true;
  }

  WNDCLASSEXW window_class{};
  window_class.cbSize = sizeof(window_class);
  window_class.style = CS_HREDRAW | CS_VREDRAW;
  window_class.hInstance = instance;
  window_class.hCursor = LoadCursorW(nullptr, IDC_HAND);
  window_class.hbrBackground = nullptr;
  window_class.lpfnWndProc = &RecordingStatusOverlay::WindowProc;
  window_class.lpszClassName = kWindowClassName;

  window_class_ = RegisterClassExW(&window_class);
  return window_class_ != 0;
}

void RecordingStatusOverlay::Paint(HDC hdc) const {
  RECT client_rect{};
  GetClientRect(window_, &client_rect);

  HBRUSH background_brush = CreateSolidBrush(RGB(28, 28, 32));
  FillRect(hdc, &client_rect, background_brush);
  DeleteObject(background_brush);

  HPEN border_pen = CreatePen(PS_SOLID, 1, RGB(64, 64, 72));
  HGDIOBJ old_pen = SelectObject(hdc, border_pen);
  HGDIOBJ old_brush = SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));
  Rectangle(hdc, client_rect.left, client_rect.top, client_rect.right,
            client_rect.bottom);
  SelectObject(hdc, old_brush);
  SelectObject(hdc, old_pen);
  DeleteObject(border_pen);

  if (indicator_visible_) {
    HBRUSH indicator_brush = CreateSolidBrush(RGB(255, 59, 48));
    HGDIOBJ old_indicator_brush = SelectObject(hdc, indicator_brush);
    HPEN indicator_pen = CreatePen(PS_SOLID, 1, RGB(255, 59, 48));
    HGDIOBJ old_indicator_pen = SelectObject(hdc, indicator_pen);
    Ellipse(hdc, 12, 16, 24, 28);
    SelectObject(hdc, old_indicator_pen);
    SelectObject(hdc, old_indicator_brush);
    DeleteObject(indicator_pen);
    DeleteObject(indicator_brush);
  }

  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(255, 255, 255));

  RECT title_rect{32, 8, client_rect.right - 8, 24};
  DrawTextW(hdc, L"Recording", -1, &title_rect,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);

  const std::wstring elapsed_text = BuildElapsedText(started_at_);
  RECT elapsed_rect{32, 22, client_rect.right - 8, client_rect.bottom - 8};
  DrawTextW(hdc, elapsed_text.c_str(), -1, &elapsed_rect,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

void RecordingStatusOverlay::UpdateWindowText() {
  if (window_ == nullptr) {
    return;
  }

  InvalidateRect(window_, nullptr, FALSE);
  UpdateWindow(window_);
}

LRESULT CALLBACK RecordingStatusOverlay::WindowProc(HWND hwnd, UINT message,
                                                    WPARAM wparam,
                                                    LPARAM lparam) {
  RecordingStatusOverlay* overlay =
      reinterpret_cast<RecordingStatusOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

  if (message == WM_NCCREATE) {
    auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(lparam);
    overlay = static_cast<RecordingStatusOverlay*>(create_struct->lpCreateParams);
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
    case WM_ERASEBKGND:
      return TRUE;
    case WM_TIMER:
      if (wparam == kBlinkTimerId) {
        overlay->indicator_visible_ = !overlay->indicator_visible_;
        overlay->UpdateWindowText();
      } else if (wparam == kElapsedTimerId) {
        overlay->UpdateWindowText();
      }
      return 0;
    case WM_LBUTTONUP:
      PostMessageW(overlay->owner_, overlay->stop_message_, 0, 0);
      return 0;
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
