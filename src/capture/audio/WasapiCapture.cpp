#include "capture/audio/WasapiCapture.h"

#include "platform/Logger.h"

#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>

#include <algorithm>
#include <string>

namespace snipr::capture::audio {
namespace {

std::wstring HResultToString(const HRESULT result) {
  wchar_t buffer[32]{};
  swprintf_s(buffer, L"0x%08X", static_cast<unsigned int>(result));
  return buffer;
}

}  // namespace

bool WasapiCapture::Initialize(const Source source) {
  Stop();
  source_ = source;

  HRESULT result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                    CLSCTX_ALL, IID_PPV_ARGS(device_enumerator_.GetAddressOf()));
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"MMDeviceEnumerator creation failed: ") +
                            HResultToString(result));
    return false;
  }

  const EDataFlow data_flow = source == Source::kSystemLoopback ? eRender : eCapture;
  result = device_enumerator_->GetDefaultAudioEndpoint(data_flow, eConsole,
                                                       device_.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"GetDefaultAudioEndpoint failed: ") +
                            HResultToString(result));
    return false;
  }

  result = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                             reinterpret_cast<void**>(audio_client_.GetAddressOf()));
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Audio client activation failed: ") +
                            HResultToString(result));
    return false;
  }

  if (!CreateDesiredFormat(&format_)) {
    return false;
  }

  const DWORD stream_flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                             AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY |
                             (source == Source::kSystemLoopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);
  result = audio_client_->Initialize(AUDCLNT_SHAREMODE_SHARED, stream_flags, 0, 0,
                                     reinterpret_cast<WAVEFORMATEX*>(&format_), nullptr);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Audio client initialize failed: ") +
                            HResultToString(result));
    return false;
  }

  result = audio_client_->GetService(IID_PPV_ARGS(capture_client_.GetAddressOf()));
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Audio capture client acquisition failed: ") +
                            HResultToString(result));
    return false;
  }

  initialized_ = true;
  return true;
}

bool WasapiCapture::Start() {
  if (!initialized_ || audio_client_ == nullptr) {
    return false;
  }

  const HRESULT result = audio_client_->Start();
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Audio client start failed: ") +
                            HResultToString(result));
    return false;
  }

  started_ = true;
  return true;
}

void WasapiCapture::Stop() {
  if (started_ && audio_client_ != nullptr) {
    audio_client_->Stop();
  }

  started_ = false;
  initialized_ = false;
  capture_client_.Reset();
  audio_client_.Reset();
  device_.Reset();
  device_enumerator_.Reset();
}

bool WasapiCapture::Poll(std::vector<float>* interleaved_stereo_frames) {
  if (!started_ || capture_client_ == nullptr || interleaved_stereo_frames == nullptr) {
    return false;
  }

  bool received_audio = false;
  for (;;) {
    UINT32 packet_frames = 0;
    HRESULT result = capture_client_->GetNextPacketSize(&packet_frames);
    if (FAILED(result) || packet_frames == 0) {
      break;
    }

    BYTE* buffer = nullptr;
    UINT32 frames_available = 0;
    DWORD flags = 0;
    result = capture_client_->GetBuffer(&buffer, &frames_available, &flags, nullptr, nullptr);
    if (FAILED(result)) {
      platform::Logger::Error(std::wstring(L"Audio capture GetBuffer failed: ") +
                              HResultToString(result));
      return received_audio;
    }

    const size_t start_size = interleaved_stereo_frames->size();
    interleaved_stereo_frames->resize(start_size + static_cast<size_t>(frames_available) * 2);
    float* destination = interleaved_stereo_frames->data() + start_size;

    if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || buffer == nullptr) {
      std::fill(destination, destination + static_cast<ptrdiff_t>(frames_available) * 2, 0.0f);
    } else {
      const auto* source = reinterpret_cast<const float*>(buffer);
      for (UINT32 frame = 0; frame < frames_available; ++frame) {
        const float left = source[frame * 2];
        const float right = source[frame * 2 + 1];
        destination[frame * 2] = left;
        destination[frame * 2 + 1] = right;
      }
    }

    capture_client_->ReleaseBuffer(frames_available);
    received_audio = true;
  }

  return received_audio;
}

bool WasapiCapture::CreateDesiredFormat(WAVEFORMATEXTENSIBLE* format) const {
  if (format == nullptr) {
    return false;
  }

  *format = {};
  format->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
  format->Format.nChannels = 2;
  format->Format.nSamplesPerSec = 48000;
  format->Format.wBitsPerSample = 32;
  format->Format.nBlockAlign = format->Format.nChannels * (format->Format.wBitsPerSample / 8);
  format->Format.nAvgBytesPerSec =
      format->Format.nSamplesPerSec * format->Format.nBlockAlign;
  format->Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
  format->Samples.wValidBitsPerSample = 32;
  format->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
  format->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
  return true;
}

}  // namespace snipr::capture::audio
