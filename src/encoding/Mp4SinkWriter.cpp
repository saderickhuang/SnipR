#include "encoding/Mp4SinkWriter.h"

#include "platform/Logger.h"

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfobjects.h>

#include <algorithm>
#include <string>

namespace snipr::encoding {
namespace {

constexpr UINT32 kAudioSampleRate = 48000;
constexpr UINT32 kAudioChannels = 2;
constexpr UINT32 kAudioBitsPerSample = 16;
constexpr UINT32 kAudioBytesPerFrame =
    kAudioChannels * (kAudioBitsPerSample / 8);

std::wstring HResultToString(const HRESULT result) {
  wchar_t buffer[32]{};
  swprintf_s(buffer, L"0x%08X", static_cast<unsigned int>(result));
  return buffer;
}

bool SetAttributeSize(IMFMediaType* media_type, const GUID& key, UINT32 width,
                      UINT32 height) {
  return SUCCEEDED(MFSetAttributeSize(media_type, key, width, height));
}

bool SetAttributeRatio(IMFMediaType* media_type, const GUID& key,
                       UINT32 numerator, UINT32 denominator) {
  return SUCCEEDED(MFSetAttributeRatio(media_type, key, numerator, denominator));
}

}  // namespace

bool Mp4SinkWriter::Initialize(const std::wstring& output_path, const UINT32 width,
                               const UINT32 height, const UINT32 frame_rate,
                               const bool include_audio) {
  Finalize();

  include_audio_ = include_audio;

  Microsoft::WRL::ComPtr<IMFAttributes> attributes;
  HRESULT result = MFCreateAttributes(attributes.GetAddressOf(), 2);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"MFCreateAttributes failed: ") +
                            HResultToString(result));
    return false;
  }

  attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
  attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);

  result = MFCreateSinkWriterFromURL(output_path.c_str(), nullptr, attributes.Get(),
                                     sink_writer_.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"MFCreateSinkWriterFromURL failed: ") +
                            HResultToString(result));
    return false;
  }

  if (!InitializeVideoStream(width, height, frame_rate)) {
    Finalize();
    return false;
  }

  if (include_audio_ && !InitializeAudioStream()) {
    Finalize();
    return false;
  }

  result = sink_writer_->BeginWriting();
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"BeginWriting failed: ") +
                            HResultToString(result));
    Finalize();
    return false;
  }

  initialized_ = true;
  return true;
}

bool Mp4SinkWriter::WriteVideoFrame(std::span<const std::uint8_t> bgra_frame,
                                    const UINT32 width, const UINT32 height,
                                    const LONGLONG timestamp_100ns,
                                    const LONGLONG duration_100ns) {
  if (!initialized_ || sink_writer_ == nullptr) {
    return false;
  }

  Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
  const DWORD buffer_size = static_cast<DWORD>(bgra_frame.size());
  HRESULT result = MFCreateMemoryBuffer(buffer_size, buffer.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"MFCreateMemoryBuffer(video) failed: ") +
                            HResultToString(result));
    return false;
  }

  std::uint8_t* destination = nullptr;
  result = buffer->Lock(&destination, nullptr, nullptr);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Video buffer lock failed: ") +
                            HResultToString(result));
    return false;
  }

  const UINT32 stride = width * 4;
  for (UINT32 row = 0; row < height; ++row) {
    const auto* source_row =
        bgra_frame.data() + static_cast<size_t>(height - 1 - row) * stride;
    memcpy(destination + static_cast<size_t>(row) * stride, source_row, stride);
  }
  buffer->Unlock();
  buffer->SetCurrentLength(buffer_size);

  Microsoft::WRL::ComPtr<IMFSample> sample;
  result = MFCreateSample(sample.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"MFCreateSample(video) failed: ") +
                            HResultToString(result));
    return false;
  }

  sample->AddBuffer(buffer.Get());
  sample->SetSampleTime(timestamp_100ns);
  sample->SetSampleDuration(duration_100ns);

  result = sink_writer_->WriteSample(video_stream_index_, sample.Get());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"WriteSample(video) failed: ") +
                            HResultToString(result) + L", frame=" +
                            std::to_wstring(width) + L"x" + std::to_wstring(height));
    return false;
  }

  return true;
}

bool Mp4SinkWriter::WriteAudioFrames(std::span<const std::int16_t> pcm_frames,
                                     const UINT32 frames_per_channel,
                                     const UINT32 channels,
                                     const UINT32 sample_rate,
                                     const LONGLONG timestamp_100ns) {
  if (!initialized_ || !include_audio_ || sink_writer_ == nullptr || channels == 0) {
    return false;
  }

  Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
  const DWORD buffer_size =
      static_cast<DWORD>(pcm_frames.size_bytes());
  HRESULT result = MFCreateMemoryBuffer(buffer_size, buffer.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"MFCreateMemoryBuffer(audio) failed: ") +
                            HResultToString(result));
    return false;
  }

  std::uint8_t* destination = nullptr;
  result = buffer->Lock(&destination, nullptr, nullptr);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"Audio buffer lock failed: ") +
                            HResultToString(result));
    return false;
  }

  memcpy(destination, pcm_frames.data(), pcm_frames.size_bytes());
  buffer->Unlock();
  buffer->SetCurrentLength(buffer_size);

  Microsoft::WRL::ComPtr<IMFSample> sample;
  result = MFCreateSample(sample.GetAddressOf());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"MFCreateSample(audio) failed: ") +
                            HResultToString(result));
    return false;
  }

  sample->AddBuffer(buffer.Get());
  sample->SetSampleTime(timestamp_100ns);
  sample->SetSampleDuration((static_cast<LONGLONG>(frames_per_channel) * 10000000LL) /
                            sample_rate);

  result = sink_writer_->WriteSample(audio_stream_index_, sample.Get());
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"WriteSample(audio) failed: ") +
                            HResultToString(result));
    return false;
  }

  return true;
}

void Mp4SinkWriter::Finalize() {
  if (sink_writer_ != nullptr) {
    if (initialized_) {
      const HRESULT result = sink_writer_->Finalize();
      if (FAILED(result)) {
        platform::Logger::Error(std::wstring(L"Sink writer finalize failed: ") +
                                HResultToString(result));
      }
    }
    sink_writer_.Reset();
  }

  initialized_ = false;
}

bool Mp4SinkWriter::InitializeVideoStream(const UINT32 width, const UINT32 height,
                                          const UINT32 frame_rate) {
  Microsoft::WRL::ComPtr<IMFMediaType> output_media_type;
  HRESULT result = MFCreateMediaType(output_media_type.GetAddressOf());
  if (FAILED(result)) {
    return false;
  }

  output_media_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  output_media_type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
  output_media_type->SetUINT32(MF_MT_AVG_BITRATE,
                               std::max(width * height * frame_rate * 4U, 4U * 1024U * 1024U));
  output_media_type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
  if (!SetAttributeSize(output_media_type.Get(), MF_MT_FRAME_SIZE, width, height) ||
      !SetAttributeRatio(output_media_type.Get(), MF_MT_FRAME_RATE, frame_rate, 1) ||
      !SetAttributeRatio(output_media_type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1)) {
    return false;
  }

  result = sink_writer_->AddStream(output_media_type.Get(), &video_stream_index_);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"AddStream(video) failed: ") +
                            HResultToString(result));
    return false;
  }

  Microsoft::WRL::ComPtr<IMFMediaType> input_media_type;
  result = MFCreateMediaType(input_media_type.GetAddressOf());
  if (FAILED(result)) {
    return false;
  }

  input_media_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  input_media_type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  input_media_type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
  if (!SetAttributeSize(input_media_type.Get(), MF_MT_FRAME_SIZE, width, height) ||
      !SetAttributeRatio(input_media_type.Get(), MF_MT_FRAME_RATE, frame_rate, 1) ||
      !SetAttributeRatio(input_media_type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1)) {
    return false;
  }

  result = sink_writer_->SetInputMediaType(video_stream_index_, input_media_type.Get(),
                                           nullptr);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"SetInputMediaType(video) failed: ") +
                            HResultToString(result));
    return false;
  }

  return true;
}

bool Mp4SinkWriter::InitializeAudioStream() {
  Microsoft::WRL::ComPtr<IMFMediaType> output_media_type;
  HRESULT result = MFCreateMediaType(output_media_type.GetAddressOf());
  if (FAILED(result)) {
    return false;
  }

  output_media_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  output_media_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
  output_media_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
  output_media_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioSampleRate);
  output_media_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kAudioChannels);
  output_media_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
  output_media_type->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);

  result = sink_writer_->AddStream(output_media_type.Get(), &audio_stream_index_);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"AddStream(audio) failed: ") +
                            HResultToString(result));
    return false;
  }

  Microsoft::WRL::ComPtr<IMFMediaType> input_media_type;
  result = MFCreateMediaType(input_media_type.GetAddressOf());
  if (FAILED(result)) {
    return false;
  }

  input_media_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  input_media_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
  input_media_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, kAudioBitsPerSample);
  input_media_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioSampleRate);
  input_media_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kAudioChannels);
  input_media_type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, kAudioBytesPerFrame);
  input_media_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,
                              kAudioSampleRate * kAudioBytesPerFrame);
  input_media_type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);

  result = sink_writer_->SetInputMediaType(audio_stream_index_, input_media_type.Get(),
                                           nullptr);
  if (FAILED(result)) {
    platform::Logger::Error(std::wstring(L"SetInputMediaType(audio) failed: ") +
                            HResultToString(result));
    return false;
  }

  return true;
}

}  // namespace snipr::encoding
