#pragma once
// What this firmware calls itself: one version for the panel and the pod, and the commit it was
// built from. docs/guides/releases.md says how the number moves and how a release is cut.
//
// The version is kept by hand, on the line below and nowhere else. The commit comes from
// FirmwareStamp.h, which tools/version.py writes just before a build and Git ignores. A stamp names
// one build, so it is believed only for ten minutes: a file compiled later than that, or with no
// stamp, says "unknown" rather than name a commit the code may no longer be. Off the boards (the
// desktop checks, the web pages, the app's native library) it says "simulated", so those builds come
// out the same every time.
#include <stdint.h>

#define TRUE_HORIZON_VERSION "0.1.0-dev"

#if defined(ARDUINO) && __has_include("FirmwareStamp.h")
#include "FirmwareStamp.h"
#endif

namespace firmware {

constexpr char version[] = TRUE_HORIZON_VERSION;

// ---- Is the stamp this build's? ------------------------------------------------------------------
constexpr int stampLifeMinutes = 10;
// Days from 2000-01-01 to a date of the calendar.
constexpr int32_t daysTo(int year, int month, int day) {
  year -= month <= 2;
  int era = year / 400, yearOfEra = year - era * 400;
  int dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return era * 146097 + yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear - 730425;
}
constexpr int digit(char c) {
  return c >= '0' && c <= '9' ? c - '0' : 0;
}
// Minutes from 2000-01-01 00:00 to the compiler's own clock, as __DATE__ ("Dec  6 2026") and
// __TIME__ ("18:22:05") give it. tools/version.py counts the same minutes on the same clock.
constexpr int32_t minuteOf(const char* date, const char* time) {
  constexpr char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  int month = 0;
  for (int i = 0; i < 12; i++)
    if (months[3 * i] == date[0] && months[3 * i + 1] == date[1] && months[3 * i + 2] == date[2]) month = i + 1;
  int day = digit(date[4]) * 10 + digit(date[5]);
  int year = digit(date[7]) * 1000 + digit(date[8]) * 100 + digit(date[9]) * 10 + digit(date[10]);
  return daysTo(year, month, day) * 1440 + (digit(time[0]) * 10 + digit(time[1])) * 60 + digit(time[3]) * 10 +
         digit(time[4]);
}
// A stamp is this build's when the compiler ran within its life. The minute before allows for the
// two clocks' rounding.
constexpr bool stampFresh(int32_t stampedMinute, int32_t compiledMinute) {
  return compiledMinute >= stampedMinute - 1 && compiledMinute - stampedMinute <= stampLifeMinutes;
}
static_assert(daysTo(2000, 1, 1) == 0 && daysTo(2000, 3, 1) == 60 && daysTo(2026, 12, 10) == 9840, "the calendar");
static_assert(minuteOf("Jan  1 2000", "00:00:00") == 0 && minuteOf("Dec 10 2026", "01:36:48") == 9840 * 1440 + 96,
              "the compiler's date and time, read");
static_assert(stampFresh(100, 100) && stampFresh(100, 110) && stampFresh(100, 99), "a stamp just written is believed");
static_assert(!stampFresh(100, 111) && !stampFresh(100, 98), "an old stamp, or one from the future, is not");

// ---- The commit, and the whole name ---------------------------------------------------------------
// commit: "a1b2c3d4", "a1b2c3d4.dirty" (built with changes not committed), "unknown" or "simulated".
// full: the version, a plus and the commit, as semantic versioning writes build metadata.
#if !defined(ARDUINO)
constexpr char commit[] = "simulated";
constexpr char full[] = TRUE_HORIZON_VERSION "+simulated";
#elif defined(TRUE_HORIZON_STAMP_COMMIT)
constexpr bool stamped = stampFresh(TRUE_HORIZON_STAMP_MINUTE, minuteOf(__DATE__, __TIME__));
constexpr const char* commit = stamped ? TRUE_HORIZON_STAMP_COMMIT : "unknown";
constexpr const char* full = stamped ? TRUE_HORIZON_VERSION "+" TRUE_HORIZON_STAMP_COMMIT : TRUE_HORIZON_VERSION "+unknown";
#else
constexpr char commit[] = "unknown";
constexpr char full[] = TRUE_HORIZON_VERSION "+unknown";
#endif

// The blackbox keeps the version and the commit in 16 characters each (Blackbox.h, BOOT).
static_assert(sizeof(version) - 1 <= 16, "the version fits the blackbox's field");
#ifdef TRUE_HORIZON_STAMP_COMMIT
static_assert(sizeof(TRUE_HORIZON_STAMP_COMMIT) - 1 <= 16, "the commit fits the blackbox's field");
#endif

}  // namespace firmware
