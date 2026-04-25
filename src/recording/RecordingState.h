#pragma once

namespace snipr::recording {

enum class RecordingState {
  kIdle,
  kSelectingRegion,
  kPreparingRecording,
  kRecording,
  kStopping,
  kError,
};

const wchar_t* ToString(RecordingState state);

}  // namespace snipr::recording
