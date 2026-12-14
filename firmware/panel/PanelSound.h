#pragma once
#include <stdint.h>

// The panel's speakers: the SPK-L and SPK-R sockets, each driven by an NS4168 amplifier on one
// I2S bus (BCLK 22, WS 21, DOUT 23). Both play the same sound, so either socket works alone.
// PanelSound.cpp runs the output in its own task. The desktop renderer stubs these.
bool beginSound();
// Says the phrase recorded for this alert text (VoiceClips.h). False when there is none.
// `interrupt` cuts off what is playing; otherwise a request while playing is ignored.
bool sayPhrase(const char* text, bool interrupt);
// The phrases as they are in the program now, against the checksum they were built with (VoiceClips.h):
// part of the terrain alerting's test of itself (TerrainSelfTest, PanelAlerts.h).
bool voiceClipsIntact();
void playChime();     // A short two-note chime, at the current gain.
// The flight director's rewards, softer than an alert and never cutting one off: a rising pair
// of notes when a target is captured, the same pair with a third above it when that capture makes
// all three targets held at once (HeldCue, GuidanceCue.h), and a click for each detent while a
// target is set.
void playCapture();
void playAllHeld();
void playTick();
bool soundPlaying();  // From the request until the phrase and its short tail have played.
void setSoundGain(float gain);  // 0 to 1. 0 is silent.
