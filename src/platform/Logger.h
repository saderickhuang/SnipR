#pragma once

#include <string_view>

namespace snipr::platform {

class Logger {
 public:
  static void Initialize();
  static void Info(std::wstring_view message);
  static void Error(std::wstring_view message);
};

}  // namespace snipr::platform
