#pragma once

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <thread>

namespace snipr::recording {

class RecordingSession {
 public:
  RecordingSession() = default;
  ~RecordingSession();

  RecordingSession(const RecordingSession&) = delete;
  RecordingSession& operator=(const RecordingSession&) = delete;

  bool Start(const RECT& region, bool microphone_enabled,
             const std::filesystem::path& output_directory);
  void Stop();
  void UpdateRegion(const RECT& region);
  [[nodiscard]] RECT GetRegion() const;
  [[nodiscard]] bool IsRunning() const;
  [[nodiscard]] const std::filesystem::path& LastOutputPath() const;

 private:
  void Run(std::stop_token stop_token, RECT region, bool microphone_enabled,
           std::filesystem::path output_path);

  mutable std::mutex mutex_;
  std::jthread worker_{};
  std::atomic<bool> running_{false};
  RECT region_{};
  std::filesystem::path last_output_path_{};
};

}  // namespace snipr::recording
