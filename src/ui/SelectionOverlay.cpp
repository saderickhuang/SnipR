#include "ui/SelectionOverlay.h"

#include <wingdi.h>

#include <algorithm>
#include <string>

namespace snipr::ui {
namespace {

constexpr BYTE kOverlayAlpha = 140;
constexpr BYTE kSelectionFillAlpha = 56;
constexpr LONG kDragThreshold = 4;

LONG PointX(const LPARAM value) {
  return static_cast<LONG>(static_cast<short>(LOWORD(value)));
}

LONG PointY(const LPARAM value) {
  return static_cast<LONG>(static_cast<short>(HIWORD(value)));
}

bool IsSelectionVisible(const RECT& rect) {
  return (rect.right - rect.left) >= 1 && (rect.bottom - rect.top) >= 1;
}

bool IsSelectionLargeEnough(const RECT& rect) {
  return (rect.right - rect.left) >= 8 && (rect.bottom - rect.top) >= 8;
}

bool IsSameRect(const RECT& left, const RECT& right) {
  return left.left == right.left && left.top == right.top && left.right == right.right &&
         left.bottom == right.bottom;
}

struct WindowSearchContext {
  HWND excluded_window{};
  HWND excluded_owner{};
  POINT screen_point{};
  RECT bounds{};
  RECT result{};
  bool found{false};
};

BOOL CALLBACK FindWindowAtPoint(HWND hwnd, LPARAM lparam) {
  auto* context = reinterpret_cast<WindowSearchContext*>(lparam);
  if (context == nullptr) {
    return FALSE;
  }

  if (hwnd == context->excluded_window || hwnd == context->excluded_owner) {
    return TRUE;
  }

  if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
    return TRUE;
  }

  RECT window_rect{};
  if (!GetWindowRect(hwnd, &window_rect)) {
    return TRUE;
  }

  if (!PtInRect(&window_rect, context->screen_point)) {
    return TRUE;
  }

  context->result.left = std::max(window_rect.left, context->bounds.left);
  context->result.top = std::max(window_rect.top, context->bounds.top);
  context->result.right = std::min(window_rect.right, context->bounds.right);
  context->result.bottom = std::min(window_rect.bottom, context->bounds.bottom);
  context->found = context->result.right > context->result.left &&
                   context->result.bottom > context->result.top;
  return context->found ? FALSE : TRUE;
}

}  // namespace

bool SelectionOverlay::Show(HINSTANCE instance, HWND owner,
                            const capture::video::OutputInfo& output_info,
                            const UINT completed_message,
                            const UINT canceled_message) {
  Shutdown();

  instance_ = instance;
  owner_ = owner;
  completed_message_ = completed_message;
  canceled_message_ = canceled_message;
  bounds_ = output_info.desktop_coordinates;
  selection_rect_ = {};
  hovered_window_rect_ = {};
  drag_start_ = {};
  mouse_down_ = false;
  dragging_ = false;
  ReleaseDesktopSnapshot();

  if (!RegisterWindowClass(instance_)) {
    return false;
  }

  window_ = CreateWindowExW(
      WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kWindowClassName, L"SnipR Selection",
      WS_POPUP, bounds_.left, bounds_.top,
      bounds_.right - bounds_.left, bounds_.bottom - bounds_.top, nullptr,
      nullptr, instance_, this);

  if (window_ == nullptr) {
    return false;
  }

  if (!CaptureDesktopSnapshot()) {
    Shutdown();
    return false;
  }

  ShowWindow(window_, SW_SHOW);
  UpdateWindow(window_);
  SetForegroundWindow(window_);
  SetFocus(window_);
  return true;
}

void SelectionOverlay::Shutdown() {
  ReleaseDesktopSnapshot();

  if (window_ != nullptr) {
    DestroyWindow(window_);
    window_ = nullptr;
  }
}

bool SelectionOverlay::RegisterWindowClass(HINSTANCE instance) {
  if (window_class_ != 0) {
    return true;
  }

  WNDCLASSEXW window_class{};
  window_class.cbSize = sizeof(window_class);
  window_class.style = CS_HREDRAW | CS_VREDRAW;
  window_class.hInstance = instance;
  window_class.hCursor = LoadCursorW(nullptr, IDC_CROSS);
  window_class.hbrBackground = nullptr;
  window_class.lpfnWndProc = &SelectionOverlay::WindowProc;
  window_class.lpszClassName = kWindowClassName;

  window_class_ = RegisterClassExW(&window_class);
  return window_class_ != 0;
}

bool SelectionOverlay::CaptureDesktopSnapshot() {
  const int width = bounds_.right - bounds_.left;
  const int height = bounds_.bottom - bounds_.top;
  if (width <= 0 || height <= 0) {
    return false;
  }

  HDC screen_dc = GetDC(nullptr);
  if (screen_dc == nullptr) {
    return false;
  }

  HDC memory_dc = CreateCompatibleDC(screen_dc);
  if (memory_dc == nullptr) {
    ReleaseDC(nullptr, screen_dc);
    return false;
  }

  HBITMAP bitmap = CreateCompatibleBitmap(screen_dc, width, height);
  if (bitmap == nullptr) {
    DeleteDC(memory_dc);
    ReleaseDC(nullptr, screen_dc);
    return false;
  }

  HGDIOBJ old_bitmap = SelectObject(memory_dc, bitmap);
  const BOOL copied = BitBlt(memory_dc, 0, 0, width, height, screen_dc,
                             bounds_.left, bounds_.top, SRCCOPY | CAPTUREBLT);
  SelectObject(memory_dc, old_bitmap);

  DeleteDC(memory_dc);
  ReleaseDC(nullptr, screen_dc);

  if (!copied) {
    DeleteObject(bitmap);
    return false;
  }

  desktop_snapshot_ = bitmap;
  return true;
}

void SelectionOverlay::ReleaseDesktopSnapshot() {
  if (desktop_snapshot_ != nullptr) {
    DeleteObject(desktop_snapshot_);
    desktop_snapshot_ = nullptr;
  }
}

void SelectionOverlay::UpdateHoveredWindow(const POINT screen_point) {
  if (dragging_) {
    return;
  }

  RECT hovered_rect{};
  WindowSearchContext context{};
  context.excluded_window = window_;
  context.excluded_owner = owner_;
  context.screen_point = screen_point;
  context.bounds = bounds_;
  EnumWindows(&FindWindowAtPoint, reinterpret_cast<LPARAM>(&context));

  if (!context.found) {
    if (!IsSameRect(hovered_window_rect_, RECT{})) {
      hovered_window_rect_ = {};
      InvalidateSelectionRect();
    }
    return;
  }

  hovered_rect = context.result;
  OffsetRect(&hovered_rect, -bounds_.left, -bounds_.top);
  if (!IsSameRect(hovered_window_rect_, hovered_rect)) {
    hovered_window_rect_ = hovered_rect;
    InvalidateSelectionRect();
  }
}

bool SelectionOverlay::TryGetSelectableWindowRect(HWND window, RECT* rect) const {
  if (rect == nullptr) {
    return false;
  }

  HWND root = GetAncestor(window, GA_ROOT);
  if (root == nullptr || root == window_ || root == owner_) {
    return false;
  }

  if (!IsWindowVisible(root)) {
    return false;
  }

  RECT window_rect{};
  if (!GetWindowRect(root, &window_rect)) {
    return false;
  }

  rect->left = std::max(window_rect.left, bounds_.left);
  rect->top = std::max(window_rect.top, bounds_.top);
  rect->right = std::min(window_rect.right, bounds_.right);
  rect->bottom = std::min(window_rect.bottom, bounds_.bottom);
  return rect->right > rect->left && rect->bottom > rect->top;
}

void SelectionOverlay::InvalidateSelectionRect() {
  if (window_ == nullptr) {
    return;
  }

  RedrawWindow(window_, nullptr, nullptr,
               RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
}

void SelectionOverlay::NormalizeSelection() {
  if (selection_rect_.left > selection_rect_.right) {
    std::swap(selection_rect_.left, selection_rect_.right);
  }

  if (selection_rect_.top > selection_rect_.bottom) {
    std::swap(selection_rect_.top, selection_rect_.bottom);
  }
}

void SelectionOverlay::CompleteSelection() {
  NormalizeSelection();
  if (!IsSelectionLargeEnough(selection_rect_)) {
    return;
  }

  auto* absolute_selection = new RECT(selection_rect_);
  OffsetRect(absolute_selection, bounds_.left, bounds_.top);
  PostMessageW(owner_, completed_message_, 0,
               reinterpret_cast<LPARAM>(absolute_selection));
  Shutdown();
}

void SelectionOverlay::CancelSelection() {
  PostMessageW(owner_, canceled_message_, 0, 0);
  Shutdown();
}

void SelectionOverlay::Paint(HDC hdc) const {
  RECT client_rect{};
  GetClientRect(window_, &client_rect);

  HDC memory_dc = CreateCompatibleDC(hdc);
  HGDIOBJ old_bitmap = nullptr;
  if (memory_dc != nullptr && desktop_snapshot_ != nullptr) {
    old_bitmap = SelectObject(memory_dc, desktop_snapshot_);
    BitBlt(hdc, 0, 0, client_rect.right, client_rect.bottom, memory_dc, 0, 0,
           SRCCOPY);
  } else {
    FillRect(hdc, &client_rect,
             reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
  }

  HDC overlay_dc = CreateCompatibleDC(hdc);
  HBITMAP overlay_bitmap =
      CreateCompatibleBitmap(hdc, client_rect.right, client_rect.bottom);
  if (overlay_dc != nullptr && overlay_bitmap != nullptr) {
    HGDIOBJ old_overlay_bitmap = SelectObject(overlay_dc, overlay_bitmap);
    HBRUSH overlay_brush = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(overlay_dc, &client_rect, overlay_brush);
    DeleteObject(overlay_brush);

    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = kOverlayAlpha;
    blend.AlphaFormat = 0;
    AlphaBlend(hdc, 0, 0, client_rect.right, client_rect.bottom, overlay_dc, 0, 0,
               client_rect.right, client_rect.bottom, blend);

    SelectObject(overlay_dc, old_overlay_bitmap);
    DeleteObject(overlay_bitmap);
    DeleteDC(overlay_dc);
  }

  RECT normalized_selection = selection_rect_;
  if (normalized_selection.left > normalized_selection.right) {
    std::swap(normalized_selection.left, normalized_selection.right);
  }
  if (normalized_selection.top > normalized_selection.bottom) {
    std::swap(normalized_selection.top, normalized_selection.bottom);
  }

  if (!IsSelectionVisible(normalized_selection)) {
    normalized_selection = hovered_window_rect_;
  }

  if (!IsSelectionVisible(normalized_selection)) {
    if (old_bitmap != nullptr) {
      SelectObject(memory_dc, old_bitmap);
    }
    if (memory_dc != nullptr) {
      DeleteDC(memory_dc);
    }
    return;
  }

  if (memory_dc != nullptr && desktop_snapshot_ != nullptr) {
    BitBlt(hdc, normalized_selection.left, normalized_selection.top,
           normalized_selection.right - normalized_selection.left,
           normalized_selection.bottom - normalized_selection.top, memory_dc,
           normalized_selection.left, normalized_selection.top, SRCCOPY);
  }

  HDC selection_dc = CreateCompatibleDC(hdc);
  HBITMAP selection_bitmap = CreateCompatibleBitmap(
      hdc, normalized_selection.right - normalized_selection.left,
      normalized_selection.bottom - normalized_selection.top);
  if (selection_dc != nullptr && selection_bitmap != nullptr) {
    HGDIOBJ old_selection_bitmap = SelectObject(selection_dc, selection_bitmap);
    RECT selection_fill_rect{0, 0,
                             normalized_selection.right - normalized_selection.left,
                             normalized_selection.bottom - normalized_selection.top};
    HBRUSH selection_brush = CreateSolidBrush(RGB(0, 120, 215));
    FillRect(selection_dc, &selection_fill_rect, selection_brush);
    DeleteObject(selection_brush);

    BLENDFUNCTION selection_blend{};
    selection_blend.BlendOp = AC_SRC_OVER;
    selection_blend.SourceConstantAlpha = kSelectionFillAlpha;
    AlphaBlend(hdc, normalized_selection.left, normalized_selection.top,
               normalized_selection.right - normalized_selection.left,
               normalized_selection.bottom - normalized_selection.top, selection_dc, 0,
               0, selection_fill_rect.right, selection_fill_rect.bottom,
               selection_blend);

    SelectObject(selection_dc, old_selection_bitmap);
    DeleteObject(selection_bitmap);
    DeleteDC(selection_dc);
  }

  HPEN border_pen = CreatePen(PS_SOLID, 2, RGB(0, 120, 215));
  HGDIOBJ old_pen = SelectObject(hdc, border_pen);
  HGDIOBJ old_brush = SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));
  Rectangle(hdc, normalized_selection.left, normalized_selection.top,
            normalized_selection.right, normalized_selection.bottom);
  SelectObject(hdc, old_brush);
  SelectObject(hdc, old_pen);
  DeleteObject(border_pen);

  const LONG selection_width = normalized_selection.right - normalized_selection.left;
  const LONG selection_height = normalized_selection.bottom - normalized_selection.top;
  const std::wstring selection_text =
      std::to_wstring(selection_width) + L" x " + std::to_wstring(selection_height);

  RECT text_rect{normalized_selection.left + 8, normalized_selection.top + 8,
                 normalized_selection.left + 220, normalized_selection.top + 32};
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(255, 255, 255));
  DrawTextW(hdc, selection_text.c_str(), -1, &text_rect,
            DT_LEFT | DT_TOP | DT_SINGLELINE);

  if (old_bitmap != nullptr) {
    SelectObject(memory_dc, old_bitmap);
  }
  if (memory_dc != nullptr) {
    DeleteDC(memory_dc);
  }
}

LRESULT CALLBACK SelectionOverlay::WindowProc(HWND hwnd, UINT message,
                                              WPARAM wparam, LPARAM lparam) {
  SelectionOverlay* overlay =
      reinterpret_cast<SelectionOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

  if (message == WM_NCCREATE) {
    auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(lparam);
    overlay = static_cast<SelectionOverlay*>(create_struct->lpCreateParams);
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
      SetFocus(hwnd);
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
    case WM_LBUTTONDOWN:
      overlay->mouse_down_ = true;
      overlay->dragging_ = false;
      overlay->drag_start_.x = PointX(lparam);
      overlay->drag_start_.y = PointY(lparam);
      return 0;
    case WM_MOUSEMOVE:
      if (overlay->mouse_down_) {
        const LONG current_x = PointX(lparam);
        const LONG current_y = PointY(lparam);
        if (!overlay->dragging_ &&
            (std::abs(current_x - overlay->drag_start_.x) >= kDragThreshold ||
             std::abs(current_y - overlay->drag_start_.y) >= kDragThreshold)) {
          SetCapture(hwnd);
          overlay->dragging_ = true;
          overlay->selection_rect_ = {overlay->drag_start_.x, overlay->drag_start_.y,
                                      overlay->drag_start_.x, overlay->drag_start_.y};
        }
      }

      if (overlay->dragging_) {
        overlay->selection_rect_.left = overlay->drag_start_.x;
        overlay->selection_rect_.top = overlay->drag_start_.y;
        overlay->selection_rect_.right = PointX(lparam);
        overlay->selection_rect_.bottom = PointY(lparam);
        overlay->InvalidateSelectionRect();
      } else {
        POINT screen_point{};
        GetCursorPos(&screen_point);
        overlay->UpdateHoveredWindow(screen_point);
      }
      return 0;
    case WM_LBUTTONUP:
      if (overlay->mouse_down_ && overlay->dragging_) {
        overlay->mouse_down_ = false;
        overlay->dragging_ = false;
        ReleaseCapture();
        overlay->selection_rect_.right = PointX(lparam);
        overlay->selection_rect_.bottom = PointY(lparam);
        overlay->InvalidateSelectionRect();
        overlay->CompleteSelection();
      } else if (overlay->mouse_down_) {
        overlay->mouse_down_ = false;
        ReleaseCapture();
        if (IsSelectionVisible(overlay->hovered_window_rect_)) {
          overlay->selection_rect_ = overlay->hovered_window_rect_;
          overlay->CompleteSelection();
        }
      } else if (IsSelectionVisible(overlay->hovered_window_rect_)) {
        overlay->selection_rect_ = overlay->hovered_window_rect_;
        overlay->CompleteSelection();
      }
      return 0;
    case WM_KEYDOWN:
      if (wparam == VK_ESCAPE) {
        overlay->CancelSelection();
        return 0;
      }
      if (wparam == VK_RETURN) {
        overlay->CompleteSelection();
        return 0;
      }
      return 0;
    case WM_RBUTTONUP:
      overlay->CancelSelection();
      return 0;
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
