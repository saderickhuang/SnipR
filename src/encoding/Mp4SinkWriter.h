#pragma once

#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <span>
#include <string>

namespace snipr::encoding {

class Mp4SinkWriter {
 public:
  Mp4SinkWriter() = default;

  Mp4SinkWriter(const Mp4SinkWriter&) = delete;
  Mp4SinkWriter& operator=(const Mp4SinkWriter&) = delete;

  bool Initialize(const std::wstring& output_path, UINT32 width, UINT32 height,
                  UINT32 frame_rate, bool include_audio);
  bool WriteVideoFrame(std::span<const std::uint8_t> bgra_frame, UINT32 width,
                       UINT32 height, LONGLONG timestamp_100ns,
                       LONGLONG duration_100ns);
  bool WriteAudioFrames(std::span<const std::int16_t> pcm_frames,
                        UINT32 frames_per_channel, UINT32 channels,
                        UINT32 sample_rate, LONGLONG timestamp_100ns);
  void Finalize();

 private:
  bool InitializeVideoStream(UINT32 width, UINT32 height, UINT32 frame_rate);
  bool InitializeAudioStream();

  Microsoft::WRL::ComPtr<IMFSinkWriter> sink_writer_;
  DWORD video_stream_index_{};
  DWORD audio_stream_index_{};
  bool initialized_{};
  bool include_audio_{};
};

}  // namespace snipr::encoding
