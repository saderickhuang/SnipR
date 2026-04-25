#include "config/AppConfig.h"

#include "platform/Logger.h"

#include <shlobj_core.h>

#include <fstream>
#include <string>

namespace snipr::config {
namespace {

std::filesystem::path GetDefaultConfigDirectory() {
  PWSTR roaming_path = nullptr;
  const HRESULT result = SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT,
                                              nullptr, &roaming_path);
  if (FAILED(result) || roaming_path == nullptr) {
    return std::filesystem::current_path() / L"config";
  }

  std::filesystem::path path(roaming_path);
  CoTaskMemFree(roaming_path);
  return path / L"SnipR";
}

std::filesystem::path GetDefaultOutputDirectory() {
  PWSTR videos_path = nullptr;
  const HRESULT result = SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_DEFAULT,
                                              nullptr, &videos_path);
  if (FAILED(result) || videos_path == nullptr) {
    return std::filesystem::current_path() / L"recordings";
  }

  std::filesystem::path path(videos_path);
  CoTaskMemFree(videos_path);
  return path / L"SnipR";
}

std::wstring Utf8ToWide(const std::string& value) {
  if (value.empty()) {
    return L"";
  }

  const int length = MultiByteToWideChar(CP_UTF8, 0, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0);
  std::wstring wide_value(static_cast<size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                      wide_value.data(), length);
  return wide_value;
}

std::string WideToUtf8(const std::wstring& value) {
  if (value.empty()) {
    return "";
  }

  const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0,
                                         nullptr, nullptr);
  std::string utf8_value(static_cast<size_t>(length), '\0');
  WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                      utf8_value.data(), length, nullptr, nullptr);
  return utf8_value;
}

}  // namespace

AppConfig AppConfigStore::Load() const {
  AppConfig config{};
  config.output_directory = GetDefaultOutputDirectory();

  const std::filesystem::path config_path = GetConfigPath();
  std::ifstream input(config_path);
  if (!input.is_open()) {
    return config;
  }

  std::string line;
  while (std::getline(input, line)) {
    constexpr std::string_view kPrefix = "output_directory=";
    if (line.rfind(kPrefix.data(), 0) == 0) {
      const std::string value = line.substr(kPrefix.size());
      if (!value.empty()) {
        config.output_directory = std::filesystem::path(Utf8ToWide(value));
      }
    }
  }

  return config;
}

bool AppConfigStore::Save(const AppConfig& config) const {
  const std::filesystem::path config_path = GetConfigPath();

  std::error_code error_code;
  std::filesystem::create_directories(config_path.parent_path(), error_code);
  if (error_code) {
    platform::Logger::Error(std::wstring(L"Failed to create config directory: ") +
                            config_path.parent_path().wstring());
    return false;
  }

  std::ofstream output(config_path, std::ios::trunc);
  if (!output.is_open()) {
    platform::Logger::Error(std::wstring(L"Failed to open config file: ") +
                            config_path.wstring());
    return false;
  }

  const std::wstring output_directory = config.output_directory.wstring();
  output << "output_directory=" << WideToUtf8(output_directory) << '\n';
  return true;
}

std::filesystem::path AppConfigStore::GetConfigPath() const {
  return GetDefaultConfigDirectory() / L"settings.ini";
}

}  // namespace snipr::config
