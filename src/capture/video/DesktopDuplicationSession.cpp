#include "capture/video/DesktopDuplicationSession.h"

#include "platform/Logger.h"

#include <algorithm>
#include <string>

namespace snipr::capture::video {
namespace {

std::wstring HResultToString(const HRESULT result) {
  wchar_t buffer[32]{};
  swprintf_s(buffer, L"0x%08X", static_cast<unsigned int>(result));
  return buffer;
}

std::wstring DeviceNameToString(const wchar_t (&device_name)[32]) {
  return std::wstring(device_name);
}

RECT NormalizeDesktopRegion(const RECT& desktop_region,
                            const RECT& desktop_bounds) {
  RECT region = desktop_region;
  if (region.left > region.right) {
    std::swap(region.left, region.right);
  }
  if (region.top > region.bottom) {
    std::swap(region.top, region.bottom);
  }

  region.left = std::clamp(region.left, desktop_bounds.left, desktop_bounds.right);
  region.top = std::clamp(region.top, desktop_bounds.top, desktop_bounds.bottom);
  region.right = std::clamp(region.right, desktop_bounds.left, desktop_bounds.right);
  region.bottom = std::clamp(region.bottom, desktop_bounds.top, desktop_bounds.bottom);
  return region;
}

}  // namespace

bool DesktopDuplicationSession::Initialize() {
  if (!CreateDevice()) {
    return false;
  }

  return BindPrimaryOutput();
}

const OutputInfo& DesktopDuplicationSession::GetOutputInfo() const {
  return output_info_;
}

bool DesktopDuplicationSession::TryAcquireFrameInfo(FrameInfo* frame_info,
                                                    const UINT timeout_ms) {
  if (frame_info == nullptr || duplication_ == nullptr) {
    return false;
  }

  DXGI_OUTDUPL_FRAME_INFO duplication_frame_info{};
  Microsoft::WRL::ComPtr<IDXGIResource> desktop_resource;
  const HRESULT result = duplication_->AcquireNextFrame(
      timeout_ms, &duplication_frame_info, desktop_resource.GetAddressOf());

  if (result == DXGI_ERROR_WAIT_TIMEOUT) {
    platform::Logger::Info(L"Desktop duplication frame wait timed out");
    return false;
  }

  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"AcquireNextFrame failed: ") +
                            HResultToString(result));
    return false;
  }

  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  const HRESULT texture_result = desktop_resource.As(&texture);
  if (FAILED(texture_result)) {
    duplication_->ReleaseFrame();
    platform::Logger::Error(std::wstring(L"Frame resource cast failed: ") +
                            HResultToString(texture_result));
    return false;
  }

  D3D11_TEXTURE2D_DESC texture_desc{};
  texture->GetDesc(&texture_desc);

  frame_info->width = texture_desc.Width;
  frame_info->height = texture_desc.Height;
  frame_info->format = texture_desc.Format;
  frame_info->last_present_time = duplication_frame_info.LastPresentTime;

  duplication_->ReleaseFrame();
  return true;
}

bool DesktopDuplicationSession::TryAcquireRegionFrame(
    const RECT& desktop_region, std::vector<std::uint8_t>* bgra_pixels,
    FrameInfo* frame_info, const UINT timeout_ms) {
  if (bgra_pixels == nullptr || frame_info == nullptr || duplication_ == nullptr) {
    return false;
  }

  const RECT normalized_region =
      NormalizeDesktopRegion(desktop_region, output_info_.desktop_coordinates);
  const UINT width = static_cast<UINT>(normalized_region.right - normalized_region.left);
  const UINT height = static_cast<UINT>(normalized_region.bottom - normalized_region.top);
  if (width == 0 || height == 0) {
    return false;
  }

  DXGI_OUTDUPL_FRAME_INFO duplication_frame_info{};
  Microsoft::WRL::ComPtr<IDXGIResource> desktop_resource;
  const HRESULT acquire_result = duplication_->AcquireNextFrame(
      timeout_ms, &duplication_frame_info, desktop_resource.GetAddressOf());
  if (acquire_result == DXGI_ERROR_WAIT_TIMEOUT) {
    return false;
  }

  if (FAILED(acquire_result)) {
    platform::Logger::Error(std::wstring(L"AcquireNextFrame failed: ") +
                            HResultToString(acquire_result));
    return false;
  }

  Microsoft::WRL::ComPtr<ID3D11Texture2D> desktop_texture;
  const HRESULT texture_result = desktop_resource.As(&desktop_texture);
  if (FAILED(texture_result)) {
    duplication_->ReleaseFrame();
    platform::Logger::Error(std::wstring(L"Frame resource cast failed: ") +
                            HResultToString(texture_result));
    return false;
  }

  if (!EnsureStagingTexture(width, height)) {
    duplication_->ReleaseFrame();
    return false;
  }

  D3D11_BOX source_box{};
  source_box.left = static_cast<UINT>(normalized_region.left - output_info_.desktop_coordinates.left);
  source_box.top = static_cast<UINT>(normalized_region.top - output_info_.desktop_coordinates.top);
  source_box.right = source_box.left + width;
  source_box.bottom = source_box.top + height;
  source_box.front = 0;
  source_box.back = 1;

  device_context_->CopySubresourceRegion(staging_texture_.Get(), 0, 0, 0, 0,
                                         desktop_texture.Get(), 0, &source_box);

  D3D11_MAPPED_SUBRESOURCE mapped_resource{};
  const HRESULT map_result =
      device_context_->Map(staging_texture_.Get(), 0, D3D11_MAP_READ, 0,
                           &mapped_resource);
  if (FAILED(map_result)) {
    duplication_->ReleaseFrame();
    platform::Logger::Error(std::wstring(L"Map staging texture failed: ") +
                            HResultToString(map_result));
    return false;
  }

  const UINT destination_stride = width * 4;
  bgra_pixels->resize(static_cast<size_t>(destination_stride) * height);
  auto* destination = bgra_pixels->data();
  const auto* source = static_cast<const std::uint8_t*>(mapped_resource.pData);
  for (UINT row = 0; row < height; ++row) {
    memcpy(destination + static_cast<size_t>(row) * destination_stride,
           source + static_cast<size_t>(row) * mapped_resource.RowPitch,
           destination_stride);
  }

  device_context_->Unmap(staging_texture_.Get(), 0);
  duplication_->ReleaseFrame();

  frame_info->width = width;
  frame_info->height = height;
  frame_info->format = DXGI_FORMAT_B8G8R8A8_UNORM;
  frame_info->last_present_time = duplication_frame_info.LastPresentTime;
  return true;
}

bool DesktopDuplicationSession::CreateDevice() {
  constexpr D3D_FEATURE_LEVEL feature_levels[] = {
      D3D_FEATURE_LEVEL_11_1,
      D3D_FEATURE_LEVEL_11_0,
      D3D_FEATURE_LEVEL_10_1,
      D3D_FEATURE_LEVEL_10_0,
  };

  UINT creation_flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
  creation_flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

  D3D_FEATURE_LEVEL feature_level{};
  const HRESULT result = D3D11CreateDevice(
      nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, creation_flags,
      feature_levels, static_cast<UINT>(std::size(feature_levels)),
      D3D11_SDK_VERSION, device_.GetAddressOf(), &feature_level,
      device_context_.GetAddressOf());

  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"D3D11CreateDevice failed: ") +
                            HResultToString(result));
    return false;
  }

  platform::Logger::Info(std::wstring(L"D3D11 device created at feature level ") +
                         std::to_wstring(feature_level));
  return true;
}

bool DesktopDuplicationSession::BindPrimaryOutput() {
  Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
  HRESULT result = device_.As(&dxgi_device);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Query IDXGIDevice failed: ") +
                            HResultToString(result));
    return false;
  }

  result = dxgi_device->GetAdapter(adapter_.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"GetAdapter failed: ") +
                            HResultToString(result));
    return false;
  }

  result = adapter_->EnumOutputs(0, output_.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"EnumOutputs failed: ") +
                            HResultToString(result));
    return false;
  }

  result = output_.As(&output1_);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Query IDXGIOutput1 failed: ") +
                            HResultToString(result));
    return false;
  }

  result = output_->GetDesc(&output_desc_);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"GetDesc failed: ") +
                            HResultToString(result));
    return false;
  }

  result = output1_->DuplicateOutput(device_.Get(), duplication_.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"DuplicateOutput failed: ") +
                            HResultToString(result));
    return false;
  }

  const LONG width = output_desc_.DesktopCoordinates.right -
                     output_desc_.DesktopCoordinates.left;
  const LONG height = output_desc_.DesktopCoordinates.bottom -
                      output_desc_.DesktopCoordinates.top;

  output_info_.desktop_coordinates = output_desc_.DesktopCoordinates;
  output_info_.attached_to_desktop = output_desc_.AttachedToDesktop == TRUE;
  wcscpy_s(output_info_.device_name, output_desc_.DeviceName);

  platform::Logger::Info(std::wstring(L"Desktop duplication ready for output: ") +
                         DeviceNameToString(output_info_.device_name) + L" (" +
                         std::to_wstring(width) + L"x" +
                         std::to_wstring(height) + L")");
  return true;
}

bool DesktopDuplicationSession::EnsureStagingTexture(const UINT width,
                                                     const UINT height) {
  if (staging_texture_ != nullptr && staging_width_ == width &&
      staging_height_ == height) {
    return true;
  }

  D3D11_TEXTURE2D_DESC texture_desc{};
  texture_desc.Width = width;
  texture_desc.Height = height;
  texture_desc.MipLevels = 1;
  texture_desc.ArraySize = 1;
  texture_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  texture_desc.SampleDesc.Count = 1;
  texture_desc.Usage = D3D11_USAGE_STAGING;
  texture_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

  Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_texture;
  const HRESULT result =
      device_->CreateTexture2D(&texture_desc, nullptr, staging_texture.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Create staging texture failed: ") +
                            HResultToString(result));
    return false;
  }

  staging_texture_ = staging_texture;
  staging_width_ = width;
  staging_height_ = height;
  return true;
}

}  // namespace snipr::capture::video
