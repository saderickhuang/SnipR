#pragma once

#include <filesystem>

namespace snipr::config {

struct AppConfig {
  std::filesystem::path output_directory;
};

class AppConfigStore {
 public:
  [[nodiscard]] AppConfig Load() const;
  bool Save(const AppConfig& config) const;

 private:
  [[nodiscard]] std::filesystem::path GetConfigPath() const;
};

}  // namespace snipr::config
