#pragma once

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <vector>

namespace snipr::capture::audio {

class WasapiCapture {
 public:
  enum class Source {
    kSystemLoopback,
    kMicrophone,
  };

  WasapiCapture() = default;

  WasapiCapture(const WasapiCapture&) = delete;
  WasapiCapture& operator=(const WasapiCapture&) = delete;

  bool Initialize(Source source);
  bool Start();
  void Stop();
  bool Poll(std::vector<float>* interleaved_stereo_frames);

 private:
  bool CreateDesiredFormat(WAVEFORMATEXTENSIBLE* format) const;

  Microsoft::WRL::ComPtr<IMMDeviceEnumerator> device_enumerator_;
  Microsoft::WRL::ComPtr<IMMDevice> device_;
  Microsoft::WRL::ComPtr<IAudioClient> audio_client_;
  Microsoft::WRL::ComPtr<IAudioCaptureClient> capture_client_;
  WAVEFORMATEXTENSIBLE format_{};
  Source source_{Source::kSystemLoopback};
  bool initialized_{};
  bool started_{};
};

}  // namespace snipr::capture::audio
