#pragma once
// Mutes or unmutes the default microphone or the default playback device (deafen) with Core Audio,
// for the global mute hotkeys in main.cpp. Both default roles (eConsole and eCommunications) are set,
// so apps that record or play on either one follow.

namespace audio_mute {

enum class Flow { Capture, Render };

// Flips the mute state of the default endpoint for the flow; returns 1 = now muted, 0 = now unmuted,
// -1 = no default device or Core Audio failed. Safe to call on the UI thread.
int Toggle(Flow flow);

}  // namespace audio_mute
