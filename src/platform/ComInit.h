#pragma once

#include <objbase.h>

namespace snipr::platform {

class ComInit {
 public:
  ComInit() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {
    should_uninitialize_ = result_ == S_OK || result_ == S_FALSE;
  }

  ComInit(const ComInit&) = delete;
  ComInit& operator=(const ComInit&) = delete;

  ~ComInit() {
    if (should_uninitialize_) {
      CoUninitialize();
    }
  }

  [[nodiscard]] bool IsValid() const {
    return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE;
  }

 private:
  HRESULT result_{};
  bool should_uninitialize_{false};
};

}  // namespace snipr::platform
