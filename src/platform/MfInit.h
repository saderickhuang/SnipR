#pragma once

#include <mfapi.h>

namespace snipr::platform {

class MfInit {
 public:
  MfInit() : result_(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET)) {}

  MfInit(const MfInit&) = delete;
  MfInit& operator=(const MfInit&) = delete;

  ~MfInit() {
    if (SUCCEEDED(result_)) {
      MFShutdown();
    }
  }

  [[nodiscard]] bool IsValid() const { return SUCCEEDED(result_); }

 private:
  HRESULT result_{};
};

}  // namespace snipr::platform
