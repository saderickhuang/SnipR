#include "recording/RecordingSession.h"

#include "capture/audio/WasapiCapture.h"
#include "capture/video/DesktopDuplicationSession.h"
#include "encoding/Mp4SinkWriter.h"
#include "platform/ComInit.h"
#include "platform/Logger.h"
#include "platform/MfInit.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace snipr::recording {
namespace {

constexpr UINT32 kVideoFrameRate = 30;
constexpr UINT32 kAudioSampleRate = 48000;
constexpr UINT32 kAudioChannels = 2;
constexpr UINT32 kMinEncodeWidth = 128;
constexpr UINT32 kMinEncodeHeight = 72;
constexpr UINT32 kMaxEncodeWidth = 1920;
constexpr UINT32 kMaxEncodeHeight = 1080;
constexpr auto kVideoFrameDuration = 10000000LL / kVideoFrameRate;
constexpr auto kVideoFramePeriod = std::chrono::nanoseconds(1000000000LL / kVideoFrameRate);

struct FrameSize {
  UINT32 width{};
  UINT32 height{};
};

LONG RectWidth(const RECT& rect) {
  return rect.right - rect.left;
}

LONG RectHeight(const RECT& rect) {
  return rect.bottom - rect.top;
}

std::filesystem::path BuildOutputPath(const std::filesystem::path& output_directory) {
  const auto now = std::chrono::system_clock::now();
  const auto now_time = std::chrono::system_clock::to_time_t(now);

  std::tm local_time{};
  localtime_s(&local_time, &now_time);

  wchar_t filename[64]{};
  wcsftime(filename, std::size(filename), L"SnipR_%Y%m%d_%H%M%S.mp4", &local_time);
  return output_directory / filename;
}

std::int16_t ClampToPcm16(const float sample) {
  const float clamped = std::clamp(sample, -1.0f, 1.0f);
  return static_cast<std::int16_t>(clamped * 32767.0f);
}

std::vector<std::int16_t> MixAudio(const std::vector<float>& system_audio,
                                   const std::vector<float>& microphone_audio) {
  const size_t sample_count = std::max(system_audio.size(), microphone_audio.size());
  std::vector<std::int16_t> mixed_pcm(sample_count);

  for (size_t index = 0; index < sample_count; ++index) {
    const float system_sample = index < system_audio.size() ? system_audio[index] : 0.0f;
    const float microphone_sample =
        index < microphone_audio.size() ? microphone_audio[index] * 0.7f : 0.0f;
    mixed_pcm[index] = ClampToPcm16(system_sample + microphone_sample);
  }

  return mixed_pcm;
}

UINT32 AlignEven(const UINT32 value) {
  return value % 2 == 0 ? value : value - 1;
}

FrameSize ComputeEncodeSize(const RECT& region) {
  const UINT32 source_width = static_cast<UINT32>(RectWidth(region));
  const UINT32 source_height = static_cast<UINT32>(RectHeight(region));

  double scale = 1.0;
  if (source_width > kMaxEncodeWidth || source_height > kMaxEncodeHeight) {
    scale = std::min(static_cast<double>(kMaxEncodeWidth) / source_width,
                     static_cast<double>(kMaxEncodeHeight) / source_height);
  }

  UINT32 width = static_cast<UINT32>(std::round(source_width * scale));
  UINT32 height = static_cast<UINT32>(std::round(source_height * scale));

  width = std::max(width, kMinEncodeWidth);
  height = std::max(height, kMinEncodeHeight);
  width = std::min(width, kMaxEncodeWidth);
  height = std::min(height, kMaxEncodeHeight);

  width = AlignEven(width);
  height = AlignEven(height);
  return FrameSize{width, height};
}

std::vector<std::uint8_t> ScaleBgraFrame(std::span<const std::uint8_t> source,
                                         const UINT32 source_width,
                                         const UINT32 source_height,
                                         const UINT32 target_width,
                                         const UINT32 target_height) {
  if (source_width == target_width && source_height == target_height) {
    return std::vector<std::uint8_t>(source.begin(), source.end());
  }

  std::vector<std::uint8_t> scaled(static_cast<size_t>(target_width) * target_height * 4);
  for (UINT32 y = 0; y < target_height; ++y) {
    const UINT32 src_y = static_cast<UINT32>((static_cast<std::uint64_t>(y) * source_height) /
                                             target_height);
    for (UINT32 x = 0; x < target_width; ++x) {
      const UINT32 src_x = static_cast<UINT32>((static_cast<std::uint64_t>(x) * source_width) /
                                               target_width);
      const size_t src_index = (static_cast<size_t>(src_y) * source_width + src_x) * 4;
      const size_t dst_index = (static_cast<size_t>(y) * target_width + x) * 4;
      scaled[dst_index + 0] = source[src_index + 0];
      scaled[dst_index + 1] = source[src_index + 1];
      scaled[dst_index + 2] = source[src_index + 2];
      scaled[dst_index + 3] = source[src_index + 3];
    }
  }

  return scaled;
}

}  // namespace

RecordingSession::~RecordingSession() { Stop(); }

bool RecordingSession::Start(const RECT& region, const bool microphone_enabled,
                             const std::filesystem::path& output_directory) {
  std::scoped_lock lock(mutex_);
  if (worker_.joinable()) {
    return false;
  }

  std::error_code error_code;
  std::filesystem::create_directories(output_directory, error_code);
  if (error_code) {
    platform::Logger::Error(std::wstring(L"Failed to create output directory: ") +
                            output_directory.wstring());
    return false;
  }

  last_output_path_ = BuildOutputPath(output_directory);
  region_ = region;
  running_.store(true);
  worker_ = std::jthread([this, region, microphone_enabled,
                          output_path = last_output_path_](std::stop_token stop_token) {
    Run(stop_token, region, microphone_enabled, output_path);
  });
  return true;
}

void RecordingSession::Stop() {
  std::jthread worker;
  {
    std::scoped_lock lock(mutex_);
    if (!worker_.joinable()) {
      running_.store(false);
      return;
    }

    worker = std::move(worker_);
  }

  worker.request_stop();
  worker.join();
  running_.store(false);
}

void RecordingSession::UpdateRegion(const RECT& region) {
  std::scoped_lock lock(mutex_);
  region_ = region;
}

RECT RecordingSession::GetRegion() const {
  std::scoped_lock lock(mutex_);
  return region_;
}

bool RecordingSession::IsRunning() const { return running_.load(); }

const std::filesystem::path& RecordingSession::LastOutputPath() const {
  return last_output_path_;
}

void RecordingSession::Run(std::stop_token stop_token, const RECT region,
                           const bool microphone_enabled,
                           const std::filesystem::path output_path) {
  platform::ComInit com_init;
  platform::MfInit mf_init;
  if (!com_init.IsValid() || !mf_init.IsValid()) {
    running_.store(false);
    platform::Logger::Error(L"Recording thread initialization failed");
    return;
  }

  capture::video::DesktopDuplicationSession session;
  if (!session.Initialize()) {
    running_.store(false);
    platform::Logger::Error(L"Recording session capture initialization failed");
    return;
  }

  capture::audio::WasapiCapture system_capture;
  bool system_audio_started =
      system_capture.Initialize(capture::audio::WasapiCapture::Source::kSystemLoopback) &&
      system_capture.Start();
  if (!system_audio_started) {
    platform::Logger::Error(L"System audio capture unavailable, continuing without system audio");
  }

  capture::audio::WasapiCapture microphone_capture;
  bool microphone_started = false;
  if (microphone_enabled) {
    microphone_started =
        microphone_capture.Initialize(capture::audio::WasapiCapture::Source::kMicrophone) &&
        microphone_capture.Start();
    if (!microphone_started) {
      platform::Logger::Error(L"Microphone capture unavailable, continuing without microphone");
    }
  }

  encoding::Mp4SinkWriter sink_writer;
  const FrameSize encode_size = ComputeEncodeSize(region);
  const bool include_audio = system_audio_started || microphone_started;
  if (!sink_writer.Initialize(output_path.wstring(), encode_size.width,
                              encode_size.height,
                              kVideoFrameRate, include_audio)) {
    if (include_audio &&
        sink_writer.Initialize(output_path.wstring(), encode_size.width,
                               encode_size.height,
                               kVideoFrameRate, false)) {
      platform::Logger::Error(L"Audio writer initialization failed, falling back to video-only recording");
      system_audio_started = false;
      microphone_started = false;
    } else {
      running_.store(false);
      platform::Logger::Error(L"Recording session sink writer initialization failed");
      return;
    }
  }

  platform::Logger::Info(
      std::wstring(L"Recording session started for region ") +
      std::to_wstring(region.left) + L"," + std::to_wstring(region.top) + L" " +
      std::to_wstring(RectWidth(region)) + L"x" + std::to_wstring(RectHeight(region)) +
      L", encoded as " + std::to_wstring(encode_size.width) + L"x" +
      std::to_wstring(encode_size.height) +
      L" -> " + output_path.wstring());

  std::uint64_t captured_frames = 0;
  const auto started_at = std::chrono::steady_clock::now();
  auto next_video_deadline = started_at;
  LONGLONG next_video_time = 0;
  LONGLONG next_audio_time = 0;
  std::vector<std::uint8_t> last_video_frame;
  capture::video::FrameInfo last_frame_info{};
  bool has_video_frame = false;

  while (!stop_token.stop_requested()) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= next_video_deadline) {
      capture::video::FrameInfo frame_info{};
      std::vector<std::uint8_t> bgra_frame;
      const UINT timeout_ms = has_video_frame ? 5U : 100U;
      const RECT current_region = GetRegion();
      if (session.TryAcquireRegionFrame(current_region, &bgra_frame, &frame_info,
                                        timeout_ms)) {
        last_video_frame = ScaleBgraFrame(bgra_frame, frame_info.width, frame_info.height,
                                          encode_size.width, encode_size.height);
        last_frame_info = frame_info;
        has_video_frame = true;
      }

      if (has_video_frame &&
          sink_writer.WriteVideoFrame(last_video_frame, encode_size.width,
                                      encode_size.height, next_video_time,
                                      kVideoFrameDuration)) {
        ++captured_frames;
      }

      next_video_time += kVideoFrameDuration;
      next_video_deadline = now + kVideoFramePeriod;
    }

    std::vector<float> system_audio;
    if (system_audio_started) {
      system_capture.Poll(&system_audio);
    }

    std::vector<float> microphone_audio;
    if (microphone_started) {
      microphone_capture.Poll(&microphone_audio);
    }

    if (!system_audio.empty() || !microphone_audio.empty()) {
      std::vector<std::int16_t> mixed_pcm = MixAudio(system_audio, microphone_audio);
      const UINT32 frames_per_channel =
          static_cast<UINT32>(mixed_pcm.size() / kAudioChannels);
      if (frames_per_channel > 0) {
        sink_writer.WriteAudioFrames(mixed_pcm, frames_per_channel, kAudioChannels,
                                     kAudioSampleRate, next_audio_time);
        next_audio_time +=
            (static_cast<LONGLONG>(frames_per_channel) * 10000000LL) / kAudioSampleRate;
      }
    }

    if (captured_frames != 0 && captured_frames % 120 == 0) {
      platform::Logger::Info(std::wstring(L"Capture loop frames=") +
                             std::to_wstring(captured_frames));
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  if (system_audio_started) {
    system_capture.Stop();
  }
  if (microphone_started) {
    microphone_capture.Stop();
  }
  sink_writer.Finalize();

  const auto stopped_at = std::chrono::steady_clock::now();
  const auto duration_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(stopped_at - started_at)
          .count();

  platform::Logger::Info(std::wstring(L"Recording session stopped after ") +
                         std::to_wstring(duration_ms) + L" ms, frames=" +
                         std::to_wstring(captured_frames) + L", file=" +
                         output_path.wstring());
  running_.store(false);
}

}  // namespace snipr::recording
