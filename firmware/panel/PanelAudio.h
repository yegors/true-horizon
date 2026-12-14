#pragma once
#include <initializer_list>
#include <stdint.h>
#include <string.h>
#include "PanelAlerts.h"

// What the speaker says about the one alert on the flight display. It speaks the alert as
// shown; the phrases themselves are in VoiceClips.h, found by the same text.
// How each is said is in its row of alertSpecs (PanelAlerts.h):
//  - A new alert is said at once. It cuts off a phrase of a lower level, and a warning cuts off
//    a warning; a phrase of a higher level finishes first, then the new alert is said. A caution
//    waits for a caution playing: rolling into a spiral the attitude crosses one limit after
//    another, and each cutting in made "Pitch-" "Bank-" in half a second. A notice, which tells
//    of a system and not of the flight path (GPS LOST, the disagreements, TERRAIN N/A), cuts off
//    nothing: it waits for the phrase playing, so "Terrain" is never cut to "Ter-". Calls of the moment (the
//    heights, the minimums) take over from each other, the newer the truer; a call about a setting, one
//    with a lasting mark (CHECK ALTIMETER), is not cut off by one: with the altimeter set wrong on an
//    approach, "Check altimeter" was cut off by "Approaching minimums", said again and cut off by
//    "Minimums", and never heard whole.
//  - A warning is said again 0.6 s after each phrase ends, for as long as it lasts.
//  - A caution is said again every 10 s while it lasts, unless it is being put right (PanelAlerts::
//    easing): the pilot already doing it needs no second call. One that comes back within 5 s
//    of being said whole is not said again at once, even with another said between: a value hovering on a
//    limit does not chatter, and an engine out after take-off said "Don't sink", "Terrain", "Don't
//    sink" in 3.3 s, one descent told three times.
//  - Advisories, notices, ALTITUDE and GROUND CONTACT are said once.
//  - A ground caution carried by the director's escape past its condition (PanelAlerts::carried) is not said,
//    as it comes or again: the ground ahead was told and is clear, and a "Caution, terrain" for clear ground
//    would be a false call. The ground ahead again under it is a new call, said at once.
//  - An alert that clears lets its phrase finish.
// The panel's sound output runs in its own task. `playing` is whether it is still speaking.
struct AlertVoice {
  static constexpr uint32_t warningGapMs = 600, cautionRepeatMs = 10000, cautionQuietMs = 5000;
  char current[24] = "";  // The alert as last seen; empty for none.
  PanelAlerts::Level level = PanelAlerts::None;
  char said[24] = "";  // The last alert spoken.
  uint32_t saidAt = 0, endedAt = 0;
  // The last few spoken and when, for a caution back soon after it was said (saidWithin).
  static constexpr int recentCount = 4;
  char recent[recentCount][24] = {};
  uint32_t recentAt[recentCount] = {};
  int recentNext = 0;
  bool saidWithin(const char* t, uint32_t now, uint32_t ms) const {
    for (int i = 0; i < recentCount; i++)
      if (*recent[i] && !strcmp(recent[i], t) && now - recentAt[i] < ms) return true;
    return false;
  }
  PanelAlerts::Level saidLevel = PanelAlerts::None;
  bool wasPlaying = false, waiting = false;
  bool carrying = false;  // The alert as last seen was carried (PanelAlerts::carried).

  // The alert to say now, or nullptr. `interrupt` says to cut off the phrase playing.
  const char* update(const char* text, PanelAlerts::Level alertLevel, bool playing, uint32_t now,
                     bool& interrupt, bool easing = false, bool carried = false) {
    interrupt = false;
    if (wasPlaying && !playing) endedAt = now;
    wasPlaying = playing;
    if (!text) text = "";
    // The ground ahead back under the caution an escape carried: the same banner, a new call.
    bool changed = strcmp(text, current) != 0, back = carrying && !carried && !changed;
    carrying = carried && *text;
    if (changed || back) {
      if (changed) snprintf(current, sizeof(current), "%s", text);
      level = alertLevel;
      waiting = false;
      if (!*current || carried) return nullptr;
      if (level != PanelAlerts::Warning && saidWithin(current, now, cautionQuietMs)) return nullptr;
      bool caution = level == PanelAlerts::Caution;
      const AlertSpec* playingSpec = alertSpec(said);
      bool settingPlaying = level == PanelAlerts::Advisory && saidLevel == PanelAlerts::Advisory && playingSpec &&
                      playingSpec->after;
      if (playing && (level < saidLevel || settingPlaying ||
                      (caution && (saidLevel == PanelAlerts::Caution || systemState(current))))) {
        waiting = true;
        return nullptr;
      }
      interrupt = playing;
      if (interrupt) {  // Cut off, it was not heard: not counted as said (saidWithin).
        int last = (recentNext + recentCount - 1) % recentCount;
        *recent[last] = 0;
      }
      return say(now);
    }
    if (!*current || playing) return nullptr;
    if (waiting) return say(now);
    if (!repeats()) return nullptr;
    if (level == PanelAlerts::Warning && now - endedAt >= warningGapMs) return say(now);
    if (level == PanelAlerts::Caution && now - saidAt >= cautionRepeatMs && !easing && !carried) return say(now);
    return nullptr;
  }
  static bool systemState(const char* t) {
    const AlertSpec* a = alertSpec(t);
    return a && a->kind == AlertSpec::Notice;
  }
  bool repeats() const {
    const AlertSpec* a = alertSpec(current);
    if (a && a->once) return false;
    return level == PanelAlerts::Warning || level == PanelAlerts::Caution;
  }

 private:
  const char* say(uint32_t now) {
    snprintf(said, sizeof(said), "%s", current);
    saidAt = now;
    snprintf(recent[recentNext], sizeof(recent[0]), "%s", current);
    recentAt[recentNext] = now;
    recentNext = (recentNext + 1) % recentCount;
    saidLevel = level;
    waiting = false;
    wasPlaying = true;  // Speaking starts with the request.
    return current;
  }
};

// Alert volume, set in Settings. The levels' gains are on the speaker's own scale, 0 to 1.
constexpr unsigned soundLevels = 4;
constexpr const char* soundLevelNames[soundLevels] = {"Off", "Low", "Mid", "High"};
constexpr float soundLevelGains[soundLevels] = {0, .18f, .4f, .8f};
// The terrain alerting's own cautions and its height call: the aural alerts TSO-C151c asks of a TAWS
// (Table 4-1, as Appendix 3 has it for Class C). The ground's cautions have no way to silence them but the
// inhibit; the height call has its own setting, Off among its choices.
inline bool terrainAural(const char* text) {
  if (!text) return false;
  for (const char* t : {"TERRAIN", "OBSTACLE", "TOO LOW", "SINK RATE", "DON'T SINK", "500 FT", "400 FT", "300 FT"})
    if (!strcmp(text, t)) return true;
  return false;
}
// The level an alert is said at: the one set, except that a warning is never silent, nor an alert of the
// ground. With the volume Off those are said at Low: Off quiets the other cautions, the callouts and the
// panel's own sounds, not PULL UP, STALL or "Caution, terrain". `text` is the alert as shown.
inline unsigned spokenLevel(unsigned set, PanelAlerts::Level level, const char* text = nullptr) {
  return set ? set : level == PanelAlerts::Warning || terrainAural(text) ? 1 : 0;
}
