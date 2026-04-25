#include "recording/RecordingState.h"

namespace snipr::recording {

const wchar_t* ToString(const RecordingState state) {
  switch (state) {
    case RecordingState::kIdle:
      return L"Idle";
    case RecordingState::kSelectingRegion:
      return L"Selecting Region";
    case RecordingState::kPreparingRecording:
      return L"Preparing Recording";
    case RecordingState::kRecording:
      return L"Recording";
    case RecordingState::kStopping:
      return L"Stopping";
    case RecordingState::kError:
      return L"Error";
  }

  return L"Unknown";
}

}  // namespace snipr::recording
