#include "app/App.h"

#include "capture/video/DesktopDuplicationSession.h"
#include "platform/ComInit.h"
#include "platform/Logger.h"
#include "platform/MfInit.h"

#include <shobjidl.h>
#include <shellapi.h>
#include <shlobj_core.h>
#include <wrl/client.h>

#include <system_error>
#include <string>

namespace snipr {
namespace {

constexpr wchar_t kAppTitle[] = L"SnipR";

LPCWSTR ToBoolText(const bool value) {
  return value ? L"true" : L"false";
}

std::wstring BuildTooltip(const recording::RecordingState state,
                          const bool microphone_enabled) {
  std::wstring tooltip = kAppTitle;
  tooltip += L" - ";
  tooltip += recording::ToString(state);
  tooltip += microphone_enabled ? L" - Mic On" : L" - Mic Off";
  return tooltip;
}

LONG RectWidth(const RECT& rect) {
  return rect.right - rect.left;
}

LONG RectHeight(const RECT& rect) {
  return rect.bottom - rect.top;
}

RECT NormalizeRecordingRegion(const RECT& rect) {
  RECT normalized = rect;
  if (normalized.left > normalized.right) {
    std::swap(normalized.left, normalized.right);
  }
  if (normalized.top > normalized.bottom) {
    std::swap(normalized.top, normalized.bottom);
  }

  const LONG width = RectWidth(normalized);
  const LONG height = RectHeight(normalized);
  if ((width % 2) != 0) {
    --normalized.right;
  }
  if ((height % 2) != 0) {
    --normalized.bottom;
  }
  return normalized;
}

RECT ClampRegionToOutput(const RECT& rect, const RECT& bounds) {
  RECT clamped = rect;
  const LONG width = RectWidth(rect);
  const LONG height = RectHeight(rect);
  clamped.left = std::clamp(clamped.left, bounds.left, bounds.right - width);
  clamped.top = std::clamp(clamped.top, bounds.top, bounds.bottom - height);
  clamped.right = clamped.left + width;
  clamped.bottom = clamped.top + height;
  return clamped;
}

}  // namespace

App::App(HINSTANCE instance) : instance_(instance) {}

App::~App() = default;

int App::Run() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  platform::Logger::Initialize();
  platform::Logger::Info(L"SnipR starting");

  platform::ComInit com_init;
  if (!com_init.IsValid()) {
    platform::Logger::Error(L"Failed to initialize COM");
    return 1;
  }

  platform::MfInit mf_init;
  if (!mf_init.IsValid()) {
    platform::Logger::Error(L"Failed to initialize Media Foundation");
    return 1;
  }

  platform::Logger::Info(L"Core services initialized");

  config_ = config_store_.Load();

  if (!Initialize()) {
    Shutdown();
    return 1;
  }

  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }

  Shutdown();
  platform::Logger::Info(L"SnipR exiting");

  return static_cast<int>(message.wParam);
}

bool App::Initialize() {
  const bool class_registered = RegisterWindowClass();
  platform::Logger::Info(std::wstring(L"Window class registered: ") +
                         ToBoolText(class_registered));
  if (!class_registered) {
    return false;
  }

  const bool window_created = CreateMessageWindow();
  platform::Logger::Info(std::wstring(L"Message window created: ") +
                         ToBoolText(window_created));
  if (!window_created) {
    return false;
  }

  const bool tray_initialized = InitializeTray();
  platform::Logger::Info(std::wstring(L"Tray initialized: ") +
                         ToBoolText(tray_initialized));
  if (!tray_initialized) {
    return false;
  }

  hotkeys_registered_ = RegisterHotkeys();
  platform::Logger::Info(std::wstring(L"Hotkeys registered: ") +
                         ToBoolText(hotkeys_registered_));

  const bool capture_initialized = InitializeCaptureFoundation();
  platform::Logger::Info(std::wstring(L"Capture foundation initialized: ") +
                         ToBoolText(capture_initialized));
  if (!capture_initialized) {
    TransitionTo(recording::RecordingState::kError);
    return true;
  }

  TransitionTo(recording::RecordingState::kIdle);
  return true;
}

bool App::RegisterWindowClass() {
  WNDCLASSEXW window_class{};
  window_class.cbSize = sizeof(window_class);
  window_class.hInstance = instance_;
  window_class.lpfnWndProc = &App::WindowProc;
  window_class.lpszClassName = kWindowClassName;

  window_class_ = RegisterClassExW(&window_class);
  return window_class_ != 0;
}

bool App::CreateMessageWindow() {
  message_window_ = CreateWindowExW(
      WS_EX_TOOLWINDOW, kWindowClassName, L"SnipR Message Window",
      WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, instance_, this);

  return message_window_ != nullptr;
}

bool App::InitializeTray() {
  HICON icon = LoadIconW(nullptr, IDI_APPLICATION);
  if (icon == nullptr) {
    return false;
  }

  const bool initialized =
      tray_icon_.Initialize(message_window_, kTrayCallbackMessage, icon,
                            L"SnipR - Idle");
  UpdateTrayTooltip();
  return initialized;
}

bool App::RegisterHotkeys() {
  const bool start_registered = RegisterHotKey(
      message_window_, kHotkeyStartSelection, MOD_CONTROL | MOD_SHIFT, 'R');
  const bool stop_registered =
      RegisterHotKey(message_window_, kHotkeyStopRecording, MOD_CONTROL | MOD_SHIFT,
                     'S');

  if (!start_registered || !stop_registered) {
    if (start_registered) {
      UnregisterHotKey(message_window_, kHotkeyStartSelection);
    }
    if (stop_registered) {
      UnregisterHotKey(message_window_, kHotkeyStopRecording);
    }
    return false;
  }

  return true;
}

bool App::InitializeCaptureFoundation() {
  capture::video::DesktopDuplicationSession probe_session;
  if (!probe_session.Initialize()) {
    return false;
  }

  capture_output_info_ = probe_session.GetOutputInfo();

  capture::video::FrameInfo frame_info{};
  if (probe_session.TryAcquireFrameInfo(&frame_info, 100)) {
    platform::Logger::Info(std::wstring(L"First frame acquired: ") +
                           std::to_wstring(frame_info.width) + L"x" +
                           std::to_wstring(frame_info.height) + L", format=" +
                           std::to_wstring(static_cast<unsigned int>(frame_info.format)));
  }

  return true;
}

bool App::BeginSelection() {
  if (!selection_overlay_.Show(instance_, message_window_, capture_output_info_,
                               kSelectionCompletedMessage,
                               kSelectionCanceledMessage)) {
    platform::Logger::Error(L"Failed to show selection overlay");
    return false;
  }

  return true;
}

bool App::StartRecordingSession(const RECT& region) {
  if (!recording_session_.Start(region, microphone_enabled_, GetOutputDirectory())) {
    platform::Logger::Error(L"Failed to start recording session");
    return false;
  }

  platform::Logger::Info(std::wstring(L"Recording output: ") +
                         recording_session_.LastOutputPath().wstring());
  return true;
}

void App::StopRecordingSession() {
  recording_session_.Stop();
}

void App::ShowRecordingOverlay() {
  if (!recording_status_overlay_.Show(instance_, message_window_, kOverlayStopMessage)) {
    platform::Logger::Error(L"Failed to show recording status overlay");
  }
}

void App::HideRecordingOverlay() { recording_status_overlay_.Shutdown(); }

void App::ShowRecordingRegionOverlay() {
  if (!recording_region_overlay_.Show(instance_, message_window_, selected_region_,
                                      kRecordingRegionMovedMessage)) {
    platform::Logger::Error(L"Failed to show recording region overlay");
  }
}

void App::HideRecordingRegionOverlay() { recording_region_overlay_.Shutdown(); }

void App::UnregisterHotkeys() {
  if (!hotkeys_registered_ || message_window_ == nullptr) {
    return;
  }

  UnregisterHotKey(message_window_, kHotkeyStartSelection);
  UnregisterHotKey(message_window_, kHotkeyStopRecording);
  hotkeys_registered_ = false;
}

void App::Shutdown() {
  if (shutting_down_) {
    return;
  }

  shutting_down_ = true;
  UnregisterHotkeys();
  StopRecordingSession();
  HideRecordingRegionOverlay();
  HideRecordingOverlay();
  selection_overlay_.Shutdown();
  tray_icon_.Shutdown();

  if (message_window_ != nullptr) {
    DestroyWindow(message_window_);
    message_window_ = nullptr;
  }

  if (window_class_ != 0) {
    UnregisterClassW(kWindowClassName, instance_);
    window_class_ = 0;
  }
}

void App::HandleCommand(const UINT command_id) {
  switch (command_id) {
    case kCommandStartSelection:
      if (recording_state_ == recording::RecordingState::kIdle) {
        if (BeginSelection()) {
          TransitionTo(recording::RecordingState::kSelectingRegion);
        }
      }
      return;
    case kCommandStopRecording:
      if (recording_state_ == recording::RecordingState::kSelectingRegion) {
        selection_overlay_.Shutdown();
        TransitionTo(recording::RecordingState::kIdle);
      } else if (recording_state_ != recording::RecordingState::kIdle) {
        TransitionTo(recording::RecordingState::kStopping);
        HideRecordingRegionOverlay();
        HideRecordingOverlay();
        StopRecordingSession();
        TransitionTo(recording::RecordingState::kIdle);
      }
      return;
    case kCommandToggleMicrophone:
      microphone_enabled_ = !microphone_enabled_;
      platform::Logger::Info(microphone_enabled_ ? L"Microphone enabled"
                                                 : L"Microphone disabled");
      UpdateTrayTooltip();
      return;
    case kCommandOpenOutputFolder:
      OpenOutputFolder();
      return;
    case kCommandSetOutputFolder:
      PromptForOutputDirectory();
      return;
    case kCommandExit:
      PostMessageW(message_window_, WM_CLOSE, 0, 0);
      return;
    default:
      return;
  }
}

void App::HandleHotkey(const int hotkey_id) {
  switch (hotkey_id) {
    case kHotkeyStartSelection:
      if (recording_state_ == recording::RecordingState::kIdle) {
        HandleCommand(kCommandStartSelection);
      }
      return;
    case kHotkeyStopRecording:
      if (recording_state_ != recording::RecordingState::kIdle) {
        HandleCommand(kCommandStopRecording);
      }
      return;
    default:
      return;
  }
}

void App::HandleTrayCallback(const LPARAM event) {
  const UINT tray_event = LOWORD(static_cast<DWORD>(event));

  switch (tray_event) {
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_CONTEXTMENU:
      ShowTrayMenu();
      return;
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
      HandleCommand(kCommandStartSelection);
      return;
    default:
      return;
  }
}

void App::HandleSelectionCompleted(const RECT& selection_rect) {
  selected_region_ = NormalizeRecordingRegion(selection_rect);

  platform::Logger::Info(std::wstring(L"Selection completed: left=") +
                         std::to_wstring(selected_region_.left) + L", top=" +
                         std::to_wstring(selected_region_.top) + L", width=" +
                         std::to_wstring(RectWidth(selected_region_)) + L", height=" +
                         std::to_wstring(RectHeight(selected_region_)));

  TransitionTo(recording::RecordingState::kPreparingRecording);
  if (StartRecordingSession(selected_region_)) {
    TransitionTo(recording::RecordingState::kRecording);
    ShowRecordingRegionOverlay();
    ShowRecordingOverlay();
  } else {
    TransitionTo(recording::RecordingState::kError);
  }
}

void App::HandleSelectionCanceled() {
  platform::Logger::Info(L"Selection canceled");
  TransitionTo(recording::RecordingState::kIdle);
}

void App::HandleRecordingRegionMoved(const RECT& region) {
  selected_region_ = ClampRegionToOutput(NormalizeRecordingRegion(region),
                                         capture_output_info_.desktop_coordinates);
  recording_session_.UpdateRegion(selected_region_);
  recording_region_overlay_.UpdateRegion(selected_region_);
  platform::Logger::Info(std::wstring(L"Recording region moved: left=") +
                         std::to_wstring(selected_region_.left) + L", top=" +
                         std::to_wstring(selected_region_.top) + L", width=" +
                         std::to_wstring(RectWidth(selected_region_)) + L", height=" +
                         std::to_wstring(RectHeight(selected_region_)));
}

void App::ShowTrayMenu() {
  HMENU menu = CreatePopupMenu();
  if (menu == nullptr) {
    return;
  }

  const UINT start_flags =
      MF_STRING | (recording_state_ == recording::RecordingState::kIdle
                        ? MF_ENABLED
                        : MF_GRAYED);
  const UINT stop_flags =
      MF_STRING | (recording_state_ == recording::RecordingState::kIdle
                       ? MF_GRAYED
                       : MF_ENABLED);
  const wchar_t* start_label = recording_state_ == recording::RecordingState::kIdle
                                   ? L"Start Selection\tCtrl+Shift+R"
                                   : L"Selection Unavailable";
  const wchar_t* stop_label = recording_state_ == recording::RecordingState::kSelectingRegion
                                  ? L"Cancel Selection\tCtrl+Shift+S"
                                  : L"Stop Recording\tCtrl+Shift+S";

  AppendMenuW(menu, start_flags, kCommandStartSelection, start_label);
  AppendMenuW(menu, stop_flags, kCommandStopRecording, stop_label);
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING | (microphone_enabled_ ? MF_CHECKED : MF_UNCHECKED),
              kCommandToggleMicrophone, L"Enable Microphone");
  AppendMenuW(menu, MF_STRING, kCommandOpenOutputFolder, L"Open Output Folder");
  AppendMenuW(menu, MF_STRING, kCommandSetOutputFolder, L"Set Output Folder");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kCommandExit, L"Exit");

  POINT cursor{};
  GetCursorPos(&cursor);
  SetForegroundWindow(message_window_);
  const UINT selected_command = TrackPopupMenu(
      menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, cursor.x, cursor.y,
      0, message_window_, nullptr);
  DestroyMenu(menu);

  PostMessageW(message_window_, WM_NULL, 0, 0);
  if (selected_command != 0) {
    HandleCommand(selected_command);
  }
}

void App::UpdateTrayTooltip() {
  tray_icon_.UpdateTooltip(BuildTooltip(recording_state_, microphone_enabled_));
}

void App::TransitionTo(const recording::RecordingState new_state) {
  if (recording_state_ == new_state) {
    return;
  }

  recording_state_ = new_state;
  platform::Logger::Info(std::wstring(L"State changed to: ") +
                         recording::ToString(recording_state_));
  UpdateTrayTooltip();
}

std::filesystem::path App::GetOutputDirectory() const {
  return config_.output_directory;
}

bool App::PromptForOutputDirectory() {
  Microsoft::WRL::ComPtr<IFileDialog> dialog;
  HRESULT result = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(dialog.GetAddressOf()));
  if (FAILED(result)) {
    platform::Logger::Error(L"Failed to create folder picker dialog");
    return false;
  }

  DWORD options = 0;
  dialog->GetOptions(&options);
  dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
  dialog->SetTitle(L"Select SnipR Output Folder");

  result = dialog->Show(nullptr);
  if (FAILED(result)) {
    return false;
  }

  Microsoft::WRL::ComPtr<IShellItem> shell_item;
  result = dialog->GetResult(shell_item.GetAddressOf());
  if (FAILED(result)) {
    return false;
  }

  PWSTR selected_path = nullptr;
  result = shell_item->GetDisplayName(SIGDN_FILESYSPATH, &selected_path);
  if (FAILED(result) || selected_path == nullptr) {
    return false;
  }

  config_.output_directory = std::filesystem::path(selected_path);
  CoTaskMemFree(selected_path);
  config_store_.Save(config_);

  platform::Logger::Info(std::wstring(L"Output directory set to: ") +
                         config_.output_directory.wstring());
  return true;
}

void App::OpenOutputFolder() {
  SHELLEXECUTEINFOW execute_info{};
  execute_info.cbSize = sizeof(execute_info);
  execute_info.fMask = SEE_MASK_DEFAULT;
  execute_info.lpVerb = L"open";
  const std::filesystem::path output_directory = GetOutputDirectory();
  std::error_code error_code;
  std::filesystem::create_directories(output_directory, error_code);
  const std::wstring output_directory_text = output_directory.wstring();
  execute_info.lpFile = output_directory_text.c_str();
  execute_info.nShow = SW_SHOWNORMAL;

  if (!ShellExecuteExW(&execute_info)) {
    platform::Logger::Error(L"Failed to open output folder");
  }
}

void App::OnMessageWindowDestroyed(HWND hwnd) {
  if (hwnd == message_window_) {
    message_window_ = nullptr;
  }
}

LRESULT CALLBACK App::WindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                 LPARAM lparam) {
  App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

  if (message == WM_NCCREATE) {
    auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(lparam);
    app = static_cast<App*>(create_struct->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(app));
    return TRUE;
  }

  switch (message) {
    case WM_CREATE:
      platform::Logger::Info(L"Hidden message window created");
      return 0;
    case WM_COMMAND:
      if (app != nullptr) {
        app->HandleCommand(LOWORD(wparam));
      }
      return 0;
    case WM_HOTKEY:
      if (app != nullptr) {
        app->HandleHotkey(static_cast<int>(wparam));
      }
      return 0;
    case kSelectionCompletedMessage:
      if (app != nullptr && lparam != 0) {
        auto* selection_rect = reinterpret_cast<RECT*>(lparam);
        app->HandleSelectionCompleted(*selection_rect);
        delete selection_rect;
      }
      return 0;
    case kSelectionCanceledMessage:
      if (app != nullptr) {
        app->HandleSelectionCanceled();
      }
      return 0;
    case kOverlayStopMessage:
      if (app != nullptr) {
        app->HandleCommand(kCommandStopRecording);
      }
      return 0;
    case kRecordingRegionMovedMessage:
      if (app != nullptr && lparam != 0) {
        auto* moved_region = reinterpret_cast<RECT*>(lparam);
        app->HandleRecordingRegionMoved(*moved_region);
        delete moved_region;
      }
      return 0;
    case WM_DESTROY:
      if (app != nullptr) {
        app->OnMessageWindowDestroyed(hwnd);
      }
      platform::Logger::Info(L"Hidden message window destroyed");
      PostQuitMessage(0);
      return 0;
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    default:
      break;
  }

  if (message == kTrayCallbackMessage && app != nullptr) {
    app->HandleTrayCallback(lparam);
    return 0;
  }

  return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace snipr
