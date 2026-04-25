#pragma once

#include "config/AppConfig.h"
#include "recording/RecordingState.h"
#include "recording/RecordingSession.h"
#include "ui/RecordingRegionOverlay.h"
#include "ui/RecordingStatusOverlay.h"
#include "ui/SelectionOverlay.h"
#include "ui/TrayIcon.h"

#include <windows.h>

#include <filesystem>
#include <memory>

namespace snipr {

class App {
 public:
  explicit App(HINSTANCE instance);
  ~App();

  App(const App&) = delete;
  App& operator=(const App&) = delete;

  int Run();

 private:
  static constexpr wchar_t kWindowClassName[] = L"SnipR.HiddenWindow";
  static constexpr UINT kTrayCallbackMessage = WM_APP + 1;
  static constexpr UINT kSelectionCompletedMessage = WM_APP + 2;
  static constexpr UINT kSelectionCanceledMessage = WM_APP + 3;
  static constexpr UINT kOverlayStopMessage = WM_APP + 4;
  static constexpr UINT kRecordingRegionMovedMessage = WM_APP + 5;

  enum CommandId : UINT {
    kCommandStartSelection = 1001,
    kCommandStopRecording = 1002,
    kCommandToggleMicrophone = 1003,
    kCommandOpenOutputFolder = 1004,
    kCommandSetOutputFolder = 1005,
    kCommandExit = 1006,
  };

  enum HotkeyId : int {
    kHotkeyStartSelection = 1,
    kHotkeyStopRecording = 2,
  };

  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                     LPARAM lparam);

  bool Initialize();
  bool RegisterWindowClass();
  bool CreateMessageWindow();
  bool InitializeTray();
  bool RegisterHotkeys();
  bool InitializeCaptureFoundation();
  bool BeginSelection();
  bool StartRecordingSession(const RECT& region);
  void StopRecordingSession();
  void UnregisterHotkeys();
  void Shutdown();
  void HandleCommand(UINT command_id);
  void HandleHotkey(int hotkey_id);
  void HandleTrayCallback(LPARAM event);
  void HandleSelectionCompleted(const RECT& selection_rect);
  void HandleSelectionCanceled();
  void HandleRecordingRegionMoved(const RECT& region);
  void ShowRecordingOverlay();
  void HideRecordingOverlay();
  void ShowRecordingRegionOverlay();
  void HideRecordingRegionOverlay();
  void ShowTrayMenu();
  void UpdateTrayTooltip();
  void TransitionTo(recording::RecordingState new_state);
  [[nodiscard]] std::filesystem::path GetOutputDirectory() const;
  bool PromptForOutputDirectory();
  void OpenOutputFolder();
  void OnMessageWindowDestroyed(HWND hwnd);

  HINSTANCE instance_{};
  HWND message_window_{};
  ATOM window_class_{};
  ui::TrayIcon tray_icon_{};
  recording::RecordingState recording_state_{recording::RecordingState::kIdle};
  bool microphone_enabled_{false};
  bool hotkeys_registered_{false};
  bool shutting_down_{false};
  RECT selected_region_{};
  config::AppConfigStore config_store_{};
  config::AppConfig config_{};
  capture::video::OutputInfo capture_output_info_{};
  recording::RecordingSession recording_session_{};
  ui::RecordingRegionOverlay recording_region_overlay_{};
  ui::RecordingStatusOverlay recording_status_overlay_{};
  ui::SelectionOverlay selection_overlay_{};
};

}  // namespace snipr
