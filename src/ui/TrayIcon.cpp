#include "ui/TrayIcon.h"

#include <algorithm>
#include <iterator>

namespace snipr::ui {
namespace {

void CopyTooltip(wchar_t (&target)[128], std::wstring_view source) {
  const size_t count = std::min(source.size(), std::size(target) - 1);
  source.copy(target, count);
  target[count] = L'\0';
}

}  // namespace

bool TrayIcon::Initialize(HWND owner, UINT callback_message, HICON icon,
                          std::wstring_view tooltip) {
  notify_icon_data_ = {};
  notify_icon_data_.cbSize = sizeof(notify_icon_data_);
  notify_icon_data_.hWnd = owner;
  notify_icon_data_.uID = 1;
  notify_icon_data_.uCallbackMessage = callback_message;
  notify_icon_data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  notify_icon_data_.hIcon = icon;
  notify_icon_data_.uVersion = NOTIFYICON_VERSION_4;
  CopyTooltip(notify_icon_data_.szTip, tooltip);

  initialized_ = Shell_NotifyIconW(NIM_ADD, &notify_icon_data_) == TRUE;
  if (initialized_) {
    Shell_NotifyIconW(NIM_SETVERSION, &notify_icon_data_);
  }

  return initialized_;
}

void TrayIcon::UpdateTooltip(std::wstring_view tooltip) {
  if (!initialized_) {
    return;
  }

  notify_icon_data_.uFlags = NIF_TIP;
  CopyTooltip(notify_icon_data_.szTip, tooltip);
  Shell_NotifyIconW(NIM_MODIFY, &notify_icon_data_);
  notify_icon_data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
}

void TrayIcon::Shutdown() {
  if (!initialized_) {
    return;
  }

  Shell_NotifyIconW(NIM_DELETE, &notify_icon_data_);
  initialized_ = false;
}

}  // namespace snipr::ui
