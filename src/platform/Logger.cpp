#include "platform/Logger.h"

#include <windows.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>

namespace snipr::platform {
namespace {

std::mutex g_log_mutex;

std::filesystem::path GetLogPath() {
  wchar_t temp_path[MAX_PATH]{};
  const DWORD length = GetTempPathW(MAX_PATH, temp_path);
  if (length == 0 || length > MAX_PATH) {
    return std::filesystem::path(L"snipr.log");
  }

  return std::filesystem::path(temp_path) / L"SnipR.log";
}

std::wstring BuildLine(const std::wstring_view level,
                       const std::wstring_view message) {
  const auto now = std::chrono::system_clock::now();
  const auto now_time = std::chrono::system_clock::to_time_t(now);

  std::tm local_time{};
  localtime_s(&local_time, &now_time);

  std::wostringstream stream;
  stream << L"[" << std::put_time(&local_time, L"%H:%M:%S") << L"] ["
         << level << L"] " << message << L'\n';
  return stream.str();
}

void Write(std::wstring_view level, std::wstring_view message) {
  std::scoped_lock lock(g_log_mutex);
  const std::wstring line = BuildLine(level, message);
  OutputDebugStringW(line.c_str());

  std::error_code error_code;
  std::filesystem::create_directories(GetLogPath().parent_path(), error_code);

  std::wofstream output(GetLogPath(), std::ios::app);
  if (output.is_open()) {
    output << line;
  }
}

}  // namespace

void Logger::Initialize() { Write(L"INFO", L"Logger initialized"); }

void Logger::Info(std::wstring_view message) { Write(L"INFO", message); }

void Logger::Error(std::wstring_view message) { Write(L"ERROR", message); }

}  // namespace snipr::platform
