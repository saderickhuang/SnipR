#pragma once

#include <windows.h>

#include <shellapi.h>
#include <string_view>

namespace snipr::ui {

class TrayIcon {
 public:
  TrayIcon() = default;

  TrayIcon(const TrayIcon&) = delete;
  TrayIcon& operator=(const TrayIcon&) = delete;

  bool Initialize(HWND owner, UINT callback_message, HICON icon,
                  std::wstring_view tooltip);
  void UpdateTooltip(std::wstring_view tooltip);
  void Shutdown();

 private:
  NOTIFYICONDATAW notify_icon_data_{sizeof(NOTIFYICONDATAW)};
  bool initialized_{false};
};

}  // namespace snipr::ui
