#pragma once

#include <windows.h>

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <vector>

namespace snipr::capture::video {

struct OutputInfo {
  RECT desktop_coordinates{};
  bool attached_to_desktop{false};
  wchar_t device_name[32]{};

  [[nodiscard]] LONG Width() const {
    return desktop_coordinates.right - desktop_coordinates.left;
  }

  [[nodiscard]] LONG Height() const {
    return desktop_coordinates.bottom - desktop_coordinates.top;
  }
};

struct FrameInfo {
  UINT width{};
  UINT height{};
  DXGI_FORMAT format{DXGI_FORMAT_UNKNOWN};
  LARGE_INTEGER last_present_time{};
};

class DesktopDuplicationSession {
 public:
  DesktopDuplicationSession() = default;

  DesktopDuplicationSession(const DesktopDuplicationSession&) = delete;
  DesktopDuplicationSession& operator=(const DesktopDuplicationSession&) = delete;

  bool Initialize();
  [[nodiscard]] const OutputInfo& GetOutputInfo() const;
  bool TryAcquireFrameInfo(FrameInfo* frame_info, UINT timeout_ms);
  bool TryAcquireRegionFrame(const RECT& desktop_region,
                             std::vector<std::uint8_t>* bgra_pixels,
                             FrameInfo* frame_info, UINT timeout_ms);

 private:
  bool CreateDevice();
  bool BindPrimaryOutput();
  bool EnsureStagingTexture(UINT width, UINT height);

  Microsoft::WRL::ComPtr<ID3D11Device> device_;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> device_context_;
  Microsoft::WRL::ComPtr<IDXGIAdapter> adapter_;
  Microsoft::WRL::ComPtr<IDXGIOutput> output_;
  Microsoft::WRL::ComPtr<IDXGIOutput1> output1_;
  Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication_;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_texture_;
  DXGI_OUTPUT_DESC output_desc_{};
  OutputInfo output_info_{};
  UINT staging_width_{};
  UINT staging_height_{};
};

}  // namespace snipr::capture::video
