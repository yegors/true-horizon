#pragma once
// One approach, in full: everything needed to fly it with nothing else in the cockpit. A rail of tabs on the
// left, as Settings has; the approach's name and the key that flies it stay at the top of every tab.
//
//   Brief     what a pilot briefs before starting: navaid and its Morse, course and path, minimums for this
//             aircraft's category, the final approach fix, the touchdown zone, the runway, the safe altitude,
//             the frequencies to use, and the missed approach.
//   Legs      every leg of the chosen way in, the final and the missed approach: fix, course, distance,
//             altitude with the chart's marks, speed limits and turns.
//   Profile   the final drawn side on from the coded legs: fixes, altitudes, the path, the minimums and the
//             way out; the descent rate and the time to the missed approach point for each groundspeed; the
//             notes the plate prints in its profile and plan view.
//   Minimums  every line for every category, this aircraft's in gold, heights above the touchdown zone, and
//             the plate's notes.
//   Missed    the missed approach in the plate's words, step by step from the coded legs, and its hold drawn.
//   Airport   the runways with their lights and glide-slope lights, and every frequency.
//
// Nothing here is a picture of the chart. Each figure comes from the plate's text, the FAA's coded procedure
// (CIFP) or its airport data (NASR), packed by tools/plates/pack.py.

namespace brief {
using namespace approachpack;

constexpr int left = slotW, right = W, width = right - left;  // The content, right of the rail's line.
// A part of a tab: no plate, only the hairlines that divide it from the part under it and the one beside it.
inline void pane(int x, int y, int w, int h) {
  bool last = y + h >= H - 12, wide = x + w >= right - 8;
  if (!last) hline(x <= left + 8 ? left + 1 : x - 4, wide ? W : x + w + 4, y + h + 3);
  if (!wide) vline(x + w + 4, y <= 64 ? headH + 1 : y - 4, last ? H : y + h + 3);
}

// ---- Words ---------------------------------------------------------------------------------------------
// A VHF frequency as charts print it: "128.65", "127.175", "128.50".
inline const char* mhz(uint16_t khz) {
  unsigned whole = 100 + khz / 1000, part = khz % 1000;
  return part % 10 ? fmt("%u.%03u", whole, part) : fmt("%u.%02u", whole, part / 10);
}
inline const Runway* runwayOf(const Airport& a, const Approach& p) {
  return p.runway >= 0 && p.runway < int(a.block->runways) ? &a.runways[p.runway] : nullptr;
}
inline const char* runwayName(const Runway& r) {
  static char out[5];
  name<4>(out, r.name);
  return out;
}
inline const char* surfaceName(uint8_t s) {
  static const char* const names[] = {"", "Asphalt", "Concrete", "Asphalt-concrete", "Turf", "Gravel", "Dirt", "Water",
                                      "Snow", "Other surface"};
  return s < sizeof(names) / sizeof(*names) ? names[s] : "";
}
// "HIRL · REIL · TDZL · CL · PCL"
inline void lightsWords(char* out, size_t size, uint8_t lights) {
  static const char* const edge[] = {"", "HIRL", "MIRL", "LIRL", "Lit"};
  *out = 0;
  auto add = [&](const char* s) {
    if (*s) snprintf(out + strlen(out), size - strlen(out), "%s%s", *out ? " " DOT " " : "", s);
  };
  add((lights & EdgeLights) < 5 ? edge[lights & EdgeLights] : "");
  if (lights & Reil) add("REIL");
  if (lights & TouchdownZone) add("TDZL");
  if (lights & Centreline) add("CL");
  if (lights & PilotControlled) add("PCL");
}
inline const char* commLabel(uint8_t kind) {
  static const char* const names[] = {"", "ATIS", "CLNC", "GND", "TWR", "APP", "DEP", "CTAF", "UNICOM", "WX", "CTR", "RADIO"};
  return kind < sizeof(names) / sizeof(*names) ? names[kind] : "";
}

// Morse, as the ident is heard on the audio: an ILS's "I" is sent too.
inline const char* morseOf(char c) {
  static const char* const letters[26] = {".-",   "-...", "-.-.", "-..",  ".",   "..-.", "--.",  "....", "..",
                                          ".---", "-.-",  ".-..", "--",   "-.",  "---",  ".--.", "--.-", ".-.",
                                          "...",  "-",    "..-",  "...-", ".--", "-..-", "-.--", "--.."};
  static const char* const digits[10] = {"-----", ".----", "..---", "...--", "....-",
                                         ".....", "-....", "--...", "---..", "----."};
  if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
  if (c >= '0' && c <= '9') return digits[c - '0'];
  return "";
}
// Each letter, then its dots and dashes. Returns where it ends.
inline int morse(int x, int y, const char* ident, uint16_t c) {
  for (const char* s = ident; *s; s++) {
    if (*s == '-' || *s == ' ') continue;
    char letter[2] = {*s, 0};
    x = text(b13s, x, y, letter, dim) + 5;
    for (const char* m = morseOf(*s); *m; m++) {
      if (*m == '.') {
        circle(x + 2, y - 4, 1.8f, c);
        x += 7;
      } else {
        fill(x, y - 5, 9, 3, c);
        x += 13;
      }
    }
    x += 9;
  }
  return x;
}

// Which way an altitude restriction goes, from its ARINC 424 code.
enum Sense : uint8_t { At, AtOrAbove, AtOrBelow, Between };
inline Sense senseOf(uint8_t kind) {
  switch (kind) {
    case '+': case 'H': case 'J': case 'V': case 'C': return AtOrAbove;
    case '-': case 'Y': return AtOrBelow;
    case 'B': return Between;
    default: return At;
  }
}
// An altitude as the chart prints it: a bar under "at or above", over "at or below", both for "at".
inline int marked(const Font& f, int x, int y, int alt, Sense sense, uint16_t c, Align align = Left) {
  const char* s = thousands(alt);
  int w = textWidth(f, s);
  int x0 = align == Right ? x - w : align == Centre ? x - w / 2 : x;
  text(f, x0, y, s, c);
  if (sense == AtOrAbove || sense == At) fill(x0, y + 3, w, 2, c);
  if (sense == AtOrBelow || sense == At) fill(x0, y - f.cap - 5, w, 2, c);
  return x0 + w;
}
// A leg's restriction: one figure, or "between" as the lower over the upper. Returns the left edge.
inline int legAltitude(const Font& f, int x, int y, const Leg& l, uint16_t c) {
  if (l.altitude1 == noAltitude) return x;
  Sense s = senseOf(l.altitudeKind);
  if (s == Between && l.altitude2 != noAltitude) {
    int w = textWidth(f, thousands(l.altitude1));
    marked(f, x, y, l.altitude1, AtOrBelow, c, Right);
    int end = x - w - 10;
    text(f, end + 3, y, DASH, dim, Right);
    marked(f, end - 8, y, l.altitude2, AtOrAbove, c, Right);
    return end - 8 - textWidth(f, thousands(l.altitude2));
  }
  marked(f, x, y, l.altitude1, s, c, Right);
  return x - textWidth(f, thousands(l.altitude1));
}
inline const char* roleTag(uint8_t roles) {
  return roles & FinalFix ? "FAF" : roles & MissedPoint ? "MAP" : roles & InitialFix ? "IAF" : roles & IntermediateFix ? "IF" : "";
}
// What a leg asks for where it ends at no fix; "" for a leg that ends at its fix.
inline const char* legAction(const Leg& l) {
  switch (l.pathTerm) {
    case CA: case FA: return "Climb";
    case VA: return "Heading, climb";
    case VI: return "Heading to intercept";
    case CI: return "Track to intercept";
    case VM: case FM: return "Heading, expect vectors";
    case VD: case CD: return "To the DME distance";
    case VR: case CR: return "To the radial";
    default: return "";
  }
}
// The note column: turn, fly-over, hold, arc, speed limit.
inline void legNote(char* out, size_t size, const Leg& l) {
  *out = 0;
  auto add = [&](const char* s) { snprintf(out + strlen(out), size - strlen(out), "%s%s", *out ? " " DOT " " : "", s); };
  bool hold = l.pathTerm == HM || l.pathTerm == HA || l.pathTerm == HF;
  if (hold) {
    add(l.roles & TurnLeft ? "Hold L" : "Hold R");
    if (l.length10) add(l.radius100 == 1 ? fmt("%g MIN", l.length10 / 10.f) : fmt("%g NM", l.length10 / 10.f));
  } else if (l.roles & (TurnLeft | TurnRight)) {
    add(l.roles & TurnLeft ? "L turn" : "R turn");
  }
  if (l.pathTerm == PT) add("Proc. turn");
  if (l.pathTerm == RF) add(fmt("Arc %.1f NM", l.radius100 / 100.f));
  if (l.pathTerm == AF) add("DME arc");
  if (l.pathTerm == DF && !(l.roles & (TurnLeft | TurnRight))) add("Direct");
  if (l.roles & FlyOver && !hold) add("Fly over");
  if (l.speedKt) add(fmt("%u KT", unsigned(l.speedKt)));
}
// The lines an approach has, as the minimums name them: "LPV " DOT " LNAV/VNAV " DOT " LNAV".
inline void lineNames(char* out, size_t size, const Airport& a, const Approach& p) {
  *out = 0;
  for (unsigned i = 0; i < p.minimumCount; i++) {
    char one[24];
    snprintf(one, sizeof(one), "%s", a.text(a.minimums[p.minimumFirst + i].label));
    if (strstr(one, "CIRCL")) continue;
    for (const char* tail : {" MDA", " DA"}) {
      size_t n = strlen(one), t = strlen(tail);
      if (n > t && !strcmp(one + n - t, tail)) one[n - t] = 0;
    }
    if (*one && !strstr(out, one)) snprintf(out + strlen(out), size - strlen(out), "%s%s", *out ? " " DOT " " : "", one);
  }
}
// A frequency's name without the facility's city: "SEATTLE APP 017-079 SEC" is "APP 017-079 SEC".
inline const char* commName(const char* name) {
  for (const char* word : {" APP", " DEP", " TWR", " TOWER", " GND", " CLNC", " CTR", " CENTER", " RADIO", " ATIS"}) {
    const char* at = strstr(name, word);
    size_t w = strlen(word);
    if (at && (at[w] == ' ' || !at[w])) return at + 1;
  }
  return name;
}
inline bool timedHold(const Leg& l) {
  return (l.pathTerm == HM || l.pathTerm == HA || l.pathTerm == HF) && l.radius100 == 1;
}

// The minimum for this aircraft's category on a line: altitude, visibility, and height above the touchdown zone
// (straight in) or the field (circling).
struct LineValue {
  int altitude = 0;  // 0 none, -1 not authorized.
  char visibility[16] = "";
  int height = -1;
};
inline LineValue lineValue(const Airport& a, const Approach& p, const Minimum& m, unsigned cat) {
  LineValue v;
  v.altitude = m.altitude[cat];
  formatVisibility(v.visibility, sizeof(v.visibility), m.visibility[cat]);
  bool circling = strstr(a.text(m.label), "CIRCL") != nullptr;
  float base = circling ? a.entry().elevationFt : approachFieldFt(a, p);
  if (v.altitude > 0 && isfinite(base)) v.height = int(lroundf(v.altitude - base));
  return v;
}

// The frequencies to brief, from the plate's strip, else the airport's: weather first, then approach, the
// tower or the common frequency, ground.
struct Comm {
  const char* name;
  uint16_t khz, khz2;
  uint8_t kind, flags;
};
inline unsigned comms(const Airport& a, const Approach& p, Comm* out, unsigned capacity, bool everything) {
  unsigned n = 0;
  auto from = [&](const Frequency* list, unsigned count) {
    for (unsigned i = 0; i < count && n < capacity; i++)
      if (list[i].khz) out[n++] = Comm{a.text(list[i].name), list[i].khz, list[i].khz2, list[i].kind, list[i].flags};
  };
  if (everything) {
    from(a.comms, a.block->comms);
    if (!n) from(a.frequencies + p.frequencyFirst, p.frequencyCount);
    return n;
  }
  Comm all[24];
  unsigned count = 0;
  for (unsigned i = 0; i < p.frequencyCount && count < 24; i++) {
    const Frequency& f = a.frequencies[p.frequencyFirst + i];
    if (f.khz) all[count++] = Comm{a.text(f.name), f.khz, f.khz2, f.kind, f.flags};
  }
  for (unsigned i = 0; i < a.block->comms && count < 24; i++) {  // What the plate's strip did not give.
    const Frequency& f = a.comms[i];
    bool have = false;
    for (unsigned j = 0; j < count; j++) have |= all[j].kind == f.kind || all[j].khz == f.khz;
    if (f.khz && !have) all[count++] = Comm{a.text(f.name), f.khz, f.khz2, f.kind, f.flags};
  }
  static const uint8_t order[] = {Atis, Weather, ApproachControl, Tower, Ctaf, Ground, Unicom, Clearance, Radio};
  for (uint8_t kind : order)
    for (unsigned j = 0; j < count && n < capacity; j++)
      if (all[j].kind == kind && !(kind == Weather && n && out[0].kind == Atis) && !(kind == Ctaf && n && out[n - 1].kind == Tower &&
                                                                                    out[n - 1].khz == all[j].khz)) {
        out[n++] = all[j];
        break;
      }
  return n;
}

// The final approach fix: the leg with that role, or the first of the final with an altitude.
inline const Leg* finalFix(const Airport& a, const Approach& p) {
  for (unsigned i = 0; i < p.finalCount; i++)
    if (a.legs[p.finalFirst + i].roles & FinalFix) return &a.legs[p.finalFirst + i];
  return nullptr;
}
inline float nmBetween(float lat0, float lon0, float lat1, float lon1) {
  return float(directLeg(lat0, lon0, lat1, lon1).nauticalMiles);
}

// ---- The profile ------------------------------------------------------------------------------------------
struct ProfileFix {
  char fix[7];
  float nm;  // To the end of the final: the missed approach point.
  int16_t alt1, alt2;
  uint8_t kind, roles;
};
constexpr unsigned profileCapacity = 12;
// The final's fixes, each with its distance to the missed approach point along the legs.
inline unsigned profileOf(const Airport& a, const Approach& p, ProfileFix* out) {
  unsigned n = 0;
  const Leg* previous = nullptr;
  float run[profileCapacity];
  for (unsigned i = 0; i < p.finalCount && n < profileCapacity; i++) {
    const Leg& l = a.legs[p.finalFirst + i];
    if (!isfinite(l.latitude)) continue;
    ProfileFix f{};
    name<6>(f.fix, l.fix);
    f.alt1 = l.altitude1;
    f.alt2 = l.altitude2;
    f.kind = l.altitudeKind;
    f.roles = l.roles;
    float seg = 0;
    if (previous) seg = l.length10 && l.pathTerm != IF ? l.length10 / 10.f : nmBetween(previous->latitude, previous->longitude, l.latitude, l.longitude);
    run[n] = seg;
    out[n++] = f;
    previous = &l;
  }
  if (!n) return 0;
  out[n - 1].nm = 0;
  for (int i = int(n) - 2; i >= 0; i--) out[i].nm = out[i + 1].nm + run[i + 1];
  return n;
}
inline void dashed(int x0, int x1, int y, uint16_t c, unsigned a = opaque) {
  for (int x = x0; x < x1; x += 9) fill(x, y, x + 5 < x1 ? 5 : x1 - x, 1, c, a);
}
inline void dashedLine(float x0, float y0, float x1, float y1, float w, uint16_t c) {
  float len = hypotf(x1 - x0, y1 - y0);
  for (float t = 0; t < len; t += 10) {
    float e = fminf(t + 6, len);
    stroke(x0 + (x1 - x0) * t / len, y0 + (y1 - y0) * t / len, x0 + (x1 - x0) * e / len, y0 + (y1 - y0) * e / len, w, c);
  }
}
}  // namespace brief

// ---- The rail ----------------------------------------------------------------------------------------------
inline void iconBrief(int x, int y, uint16_t c) {
  for (int i = 0; i < 3; i++) {
    circle(x - 8, y - 6 + i * 6, 1.4f, c);
    stroke(x - 4, y - 6 + i * 6, x + 9, y - 6 + i * 6, .8f, c);
  }
}
inline void iconLegs(int x, int y, uint16_t c) {
  stroke(x - 9, y + 6, x - 1, y - 4, .8f, c);
  stroke(x - 1, y - 4, x + 9, y + 2, .8f, c);
  for (float p : {-9.f, -1.f, 9.f}) circle(x + p, p < -5 ? y + 6 : p < 5 ? y - 4 : y + 2, 2.4f, c, opaque, .8f);
}
inline void iconDescent(int x, int y, uint16_t c) {
  stroke(x - 11, y - 6, x - 4, y - 6, .9f, c);
  stroke(x - 4, y - 6, x + 9, y + 5, .9f, c);
  stroke(x - 12, y + 7, x + 12, y + 7, .7f, c);
}
inline void iconMinimums(int x, int y, uint16_t c) {
  stroke(x - 11, y + 3, x + 11, y + 3, .9f, c);
  stroke(x, y - 9, x, y - 1, .8f, c);
  stroke(x - 4, y - 5, x, y - 1, .8f, c);
  stroke(x + 4, y - 5, x, y - 1, .8f, c);
}
inline void iconMissed(int x, int y, uint16_t c) {
  stroke(x - 11, y + 7, x - 2, y - 2, .9f, c);
  arc(x + 3, y - 2, 5, 270, 360, .9f, c);
  stroke(x + 3, y - 7, x + 9, y - 7, .9f, c);
  stroke(x + 9, y - 7, x + 6, y - 10, .8f, c);
  stroke(x + 9, y - 7, x + 6, y - 4, .8f, c);
}
inline void iconRunway(int x, int y, uint16_t c) {
  stroke(x - 7, y + 9, x - 3, y - 9, .8f, c);
  stroke(x + 7, y + 9, x + 3, y - 9, .8f, c);
  for (int i = 0; i < 3; i++) stroke(x, y + 6 - i * 6, x, y + 3 - i * 6, .7f, c);
}

// The rail, as Settings': the tabs, divided by hairlines, and at its foot the keys that fly the approach
// (or, while it is flown, go around and stop it).
constexpr int railTabTop = headH + 1, railTabPitch = 44;
void approachRail(const approachpack::Airport& a, const approachpack::Approach& p, unsigned k) {
  ApproachPage& pg = approachPage;
  fill(0, railTabTop, slotW, H - railTabTop, rail);
  vline(slotW, railTabTop, H);
  static const char* const names[] = {"Brief", "Legs", "Profile", "Minimums", "Missed", "Airport"};
  for (int i = 0; i < approachDetailTabs; i++) {
    int y = railTabTop + i * railTabPitch, mid = y + railTabPitch / 2;
    bool active = i == pg.tab;
    rowGround(0, y, slotW, railTabPitch - 1, active);
    uint16_t c = active ? ice : dim;
    switch (i) {
      case BriefTab: iconBrief(26, mid, c); break;
      case LegsTab: iconLegs(26, mid, c); break;
      case ProfileTab: iconDescent(26, mid, c); break;
      case MinimumsTab: iconMinimums(26, mid, c); break;
      case MissedTab: iconMissed(26, mid, c); break;
      default: iconRunway(26, mid, c);
    }
    textMid(b15s, 50, mid, names[i], active ? ice : ink);
    target(0, y, slotW, railTabPitch, ApproachDetailTab, i);
  }
  bool isFlown = flown.flyer.active && flown.index == a.index && flown.approachIndex == int(k);
  constexpr int foot = H - 52, w = slotW + 1;
  if (isFlown) {
    key(0, foot - 51, w, 52, "Go around", ApproachGoAround, 0, flown.guide.missed ? Disabled : Plain);
    key(0, foot, w, 52, pg.confirmStop ? "Confirm stop" : "Stop approach", ApproachStop, 0, pg.confirmStop ? Danger : Plain);
  } else if (flyable(a, k)) {
    int choices = joinChoices(p);
    if (pg.from >= choices) pg.from = choices - 1;
    label(16, foot - 52, "JOIN", faint);
    key(0, foot - 43, w, 44, joinName(a, p, pg.from), ApproachJoin, 0, choices > 1 ? Plain : Disabled, false, b13s);
    key(0, foot, w, 52, "Fly", ApproachFly, 0, Primary);
  } else {
    textMid(b13, slotW / 2, H - 30, "No path to fly", faint, Centre);
  }
}

// The head: the approach's name, its airport and the chart's edition, on every tab; the key back to the
// airport's approaches, and Close in the corner as on every page. The name is magenta only while this
// approach is the one flown.
constexpr int approachBackW = 108, approachBackX = closeX - approachBackW;
void approachTitle(const approachpack::Airport& a, const approachpack::Approach& p) {
  char name[48];
  approachName(name, sizeof(name), a, p);
  constexpr int keyX = approachBackX, x = slotW + 16;
  bool isFlown = flown.flyer.active && flown.index == a.index && flown.approachIndex == approachPage.selected;
  miniFlight(0, 0, slotW, headH);
  vline(slotW, 0, headH);
  hline(0, W, headH);
  {
    Clip c(x, 2, keyX - x - 12, 24);
    text(k19, x, 22, name, isFlown ? navInk : ink);
  }
  {
    // The chart's edition is always whole; a long airport name gives way to it.
    const char* where = *a.name() ? a.name() : airportNameOf(a.entry().ident);
    const char* edition = a.text(p.amendment);
    char tail[48] = "";
    if (*edition) snprintf(tail, sizeof(tail), "  " DOT "  %s", edition);
    else if (p.flags & approachpack::FromCap) snprintf(tail, sizeof(tail), "  " DOT "  NAV CANADA");
    int room = keyX - x - 12 - textWidth(b13, tail);
    char whole[112];  // Longer than fmt holds: "King County International Airport - Boeing Field".
    snprintf(whole, sizeof(whole), "%s " DOT " %s", a.entry().ident, where);
    int end = textFit(b13, x, 40, room, whole, dim);
    text(b13, end, 40, tail, faint);
  }
  headKey(closeX, approachBackW, "", ApproachBack);
  const char* ident = a.entry().ident;
  int left = keyX + (approachBackW - 16 - textWidth(b15s, ident)) / 2;
  iconChevronLeft(left + 4, headH / 2, ink);
  textMid(b15s, left + 16, headH / 2, ident, ink);
  closeKey(CloseApproach);
}

// ---- Brief ---------------------------------------------------------------------------------------------
void briefTab(const approachpack::Airport& a, const approachpack::Approach& p) {
  using namespace approachpack;
  using namespace brief;
  const unsigned cat = approachCategory();
  // Navaid, course and path, minimums.
  pane(left, 64, width, 120);
  const int col = width / 3;
  for (int i = 1; i < 3; i++) fill(left + i * col, 80, 1, 88, white, 3);
  int x = left + 18;
  char ident[7];
  name<6>(ident, p.navIdent);
  bool localizer = p.type == Ils || p.type == Loc || p.type == LocBackCourse || p.type == Lda || p.type == Sdf;
  if (p.navFrequency && *ident) {
    bool ndb = p.navFrequency & 0x8000;
    label(x, 86, fmt("%s %s", localizer ? "LOC" : ndb ? "NDB" : typeName(p.type), ident));
    int end = text(k29, x, 122, ndb ? fmt("%u", unsigned(p.navFrequency & 0x7FFF))
                                    : fmt("%u.%02u", unsigned(p.navFrequency / 100), unsigned(p.navFrequency % 100)), ink);
    if (ndb) text(b13, end + 6, 122, "kHz", dim);
    Clip c(x, 132, col - 30, 22);
    morse(x, 148, ident, ice);
  } else if (p.type == Rnav || p.type == Gps || p.type == RnavRnp) {
    if (p.flags & NeedsAuthorization)  // RNP AR: the crew's authorization, said where the navaid would be.
      label(x, 86, p.type == RnavRnp ? "RNP AR " DOT " AUTHORIZATION" : "AUTHORIZATION REQUIRED", gold);
    else
      label(x, 86, p.waasChannel ? "RNAV " DOT " WAAS CHANNEL" : p.type == RnavRnp ? "RNAV " DOT " RNP" : "RNAV");
    text(k29, x, 122, p.waasChannel ? fmt("%05lu", (unsigned long)p.waasChannel) : "GPS", ink);
    const char* id = a.text(p.approachId);
    if (*id) text(b15s, x, 148, id, ink);
    char lines[64];
    lineNames(lines, sizeof(lines), a, p);
    Clip c(x, 156, col - 26, 22);
    text(b13, x, 170, lines, dim);
  } else if (p.type == Visual) {  // Built from the runway (VisualApproach.h): the GPS's line to it.
    label(x, 86, "VISUAL " DOT " GPS PATH");
    text(k29, x, 122, "Runway", ink);
    text(b13, x, 148, "Built from it, not published", gold);
  } else {
    label(x, 86, *typeName(p.type) ? typeName(p.type) : "APPROACH");
    text(k29, x, 122, "GPS", ink);
    text(b13, x, 148, "No navaid read off the plate", faint);
  }
  x = left + col + 18;
  label(x, 86, "FINAL COURSE");
  text(k29, x, 122, p.finalCourse10 != noCourse ? fmt("%s" DEG, heading3(p.finalCourse10 / 10.f)) : DASH, ink);
  {
    const char* path = p.pathAngle100 ? fmt("%s %.2f" DEG "%s", p.type == Ils ? "GS" : flownVertically(p) ? "GP" : "VDA", p.pathAngle100 / 100.f,
                                            p.tchFt ? fmt(" " DOT " TCH %u", unsigned(p.tchFt)) : "")
                                      : ilsWithoutPath(p) ? "GS angle not read" : "No vertical path";
    text(b15s, x, 148, path, p.pathAngle100 ? ink : ilsWithoutPath(p) ? amber : dim);
    if (p.pathAngle100 && shown.gs) {
      float fpm = shown.gsKt * 6076.1f / 60 * tanf(p.pathAngle100 / 100.f * .0174533f);
      text(b13, x, 170, fmt("%s fpm at %ld kt", thousands(lroundf(fpm / 10) * 10), lroundf(shown.gsKt)), gold);
    }
  }
  x = left + 2 * col + 18;
  {
    int end = label(x, 86, "MINIMUMS ");
    label(end, 86, fmt("CAT %c", 'A' + cat), gold);
  }
  approach::Minimums m = approach::chooseMinimums(a, p, cat, flownVertically(p));
  if (isfinite(m.altitudeFt)) {
    int end = text(b20, x, 122, m.decision ? "DA" : "MDA", dim);
    text(k29, end + 7, 122, thousands(lroundf(m.altitudeFt)), ink);
    const char* line = "";
    for (unsigned i = 0; i < p.minimumCount && !*line; i++) {  // Which line it is.
      const Minimum& l = a.minimums[p.minimumFirst + i];
      if (l.altitude[cat] == int16_t(lroundf(m.altitudeFt))) line = a.text(l.label);
    }
    bool circling = strstr(line, "CIRCL") != nullptr;
    char vis[16];
    formatVisibility(vis, sizeof(vis), m.visibility);
    float base = circling ? a.entry().elevationFt : approachFieldFt(a, p);
    const char* height = isfinite(base) ? fmt("%s %ld", circling ? "HAA" : "HAT", lroundf(m.altitudeFt - base)) : "";
    text(b15s, x, 148, fmt("%s%s%s%s", height, *height && *vis ? " " DOT " " : "", vis, *vis && !strstr(vis, "RVR") ? " SM" : ""), ink);
    Clip c(x, 156, col - 26, 22);
    if (ilsWithoutPath(p) && !m.decision)
      text(b13, x, 170, fmt("%s, not the ILS", line), amber);
    else
      text(b13, x, 170, line, dim);
  } else {
    text(k29, x, 122, DASH, dim);
    if (p.type == Visual)
      text(b13, x, 148, "None: the runway in sight", dim);
    else
      text(b13, x, 148, p.flags & Briefed ? "None for this category" : "No plate on the card", amber);
  }

  // Final approach fix, touchdown zone, runway, safe altitude.
  pane(left, 190, width, 96);
  const int tile = width / 4;
  for (int i = 1; i < 4; i++) fill(left + i * tile, 204, 1, 68, white, 3);
  x = left + 18;
  if (const Leg* faf = finalFix(a, p)) {
    char fix[7];
    name<6>(fix, faf->fix);
    label(x, 212, fmt("%s %s", p.type == Ils || p.type == Gls ? "GS INTCP" : "FAF", fix));
    if (faf->altitude1 != noAltitude) marked(k22, x, 246, faf->altitude1, senseOf(faf->altitudeKind), ink);
    ProfileFix pf[profileCapacity];
    unsigned n = profileOf(a, p, pf);
    for (unsigned i = 0; i < n; i++)
      if (pf[i].roles & FinalFix) {
        text(b13, x, 272, fmt("%.1f NM to the MAP", pf[i].nm), dim);
        break;
      }
  } else {
    label(x, 212, "FINAL APPROACH FIX");
    const char* fix = a.text(p.finalFix);
    text(b15s, x, 246, *fix ? fix : DASH, *fix ? ink : dim);
  }
  x = left + tile + 18;
  label(x, 212, "TDZE");
  float field = approachFieldFt(a, p);
  text(k22, x, 246, isfinite(field) ? thousands(lroundf(field)) : DASH, ink);
  text(b13, x, 272, fmt("Field %s ft", thousands(a.entry().elevationFt)), dim);
  x = left + 2 * tile + 18;
  if (const Runway* r = runwayOf(a, p)) {
    label(x, 212, fmt("RWY %s", runwayName(*r)));
    // The landing distance where the chart or the airport data gives one shorter than the runway, and said so:
    // the Airport tab has the full length.
    unsigned length = p.landingFt ? p.landingFt : r->landingFt ? r->landingFt : r->lengthFt;
    int end = text(k22, x, 246, length ? thousands(length) : DASH, ink);
    if (length) text(b13, end + 4, 246, r->lengthFt && length < r->lengthFt ? "ft LDA" : "ft", dim);
    const char* lights = a.text(p.approachLights);
    if (!*lights) lights = a.text(r->approachLights);
    const char* vgsi = a.text(r->vgsi);
    Clip c(x, 258, tile - 24, 22);
    text(b13, x, 272, r->widthFt ? fmt("%u wide%s%s", unsigned(r->widthFt), *lights ? " " DOT " " : *vgsi ? " " DOT " " : "",
                                       *lights ? lights : vgsi)
                                 : *lights ? lights : vgsi, dim);
  } else {
    label(x, 212, "RUNWAY");
    text(k22, x, 246, "Circle", ink);
    text(b13, x, 272, "No straight-in runway", dim);
  }
  x = left + 3 * tile + 14;
  if (a.block->msas) {
    const Msa& msa = a.msas[0];
    char centre[7];
    name<6>(centre, msa.center);
    label(x, 212, "MSA");
    text(b13s, x, 234, centre, dim);
    text(b13, x, 254, fmt("%u NM", unsigned(msa.radiusNm)), faint);
    // The circle: sectors where the aircraft would be, north up; bearings on the chart are to the centre.
    const int cx = left + 4 * tile - 44, cy = 238, r = 34;
    circle(cx, cy, r, dim, opaque, .6f);
    unsigned sectors = msa.sectorCount > 4 ? 4 : msa.sectorCount;
    if (sectors <= 1) {
      textMid(b13s, cx, cy, thousands(msa.altitudeFt[0]), ink, Centre);
    } else {
      for (unsigned i = 0; i < sectors; i++) {
        float from = msa.from[i] + 180.f, to = msa.from[(i + 1) % sectors] + 180.f;
        stroke(cx, cy, cx + r * sinf(from * .0174533f), cy - r * cosf(from * .0174533f), .6f, dim);
        float span = fmodf(to - from + 720, 360), mid = (from + span / 2) * .0174533f;
        textMid(b12, cx + r * .58f * sinf(mid), cy - r * .58f * cosf(mid), fmt("%u", unsigned(msa.altitudeFt[i])), ink, Centre);
      }
    }
  } else {
    label(x, 212, "MSA");
    text(k22, x, 246, p.safeAltitudeFt ? thousands(p.safeAltitudeFt) : DASH, ink);
    text(b13, x, 272, p.safeAltitudeFt ? "100 NM safe altitude" : "None given", dim);
  }

  // Frequencies.
  pane(left, 292, width, 60);
  Comm list[4];
  unsigned n = comms(a, p, list, 4, false);
  const int cell = width / 4;
  for (unsigned i = 0; i < n; i++) {
    int cx = left + 18 + int(i) * cell;
    if (i) fill(left + int(i) * cell, 304, 1, 36, white, 3);
    {
      Clip c(cx, 300, cell - 24, 18);
      label(cx, 313, *list[i].name ? list[i].name : commLabel(list[i].kind), list[i].kind == Atis ? ice : dim);
    }
    int end = text(b20, cx, 341, mhz(list[i].khz), ink);
    if (list[i].flags & 1 || list[i].kind == Ctaf) text(b12, end + 5, 341, "CTAF", faint);
  }
  if (!n) text(b13, left + 18, 328, "No frequencies on file.", faint);

  // The missed approach.
  pane(left, 358, width, 114);
  label(left + 18, 380, "MISSED APPROACH", amber);
  const char* missed = a.text(p.missedText);
  if (p.climbFtPerNm) label(right - 18, 380, fmt("CLIMB %u FT/NM", unsigned(p.climbFtPerNm)), amber, Right);
  // With neither the plate's words nor coded steps the panel has no missed approach to show, and says so.
  const approach::Procedure* built = *missed || p.missedCount ? nullptr : builtFinal(a, unsigned(approachPage.selected));
  float climbTo = built ? missedAltitude(*built) : NAN;
  char climbs[128];  // Longer than fmt keeps.
  snprintf(climbs, sizeof(climbs), "Not read with certainty off the plate. The panel climbs straight ahead to %s; brief the rest from the chart.",
           isfinite(climbTo) ? thousands(lroundf(climbTo)) : "");
  wrapText(b15, left + 18, 403, width - 36, 21,
           *missed          ? missed
           : p.missedCount ? "Not read off the plate: see the Missed tab for the coded steps."
           : isfinite(climbTo)
               ? climbs
               : "Not read off the plate, and there are no coded steps. Brief it from the chart.",
           *missed ? ink : p.missedCount ? dim : amber, 3);
}

// ---- Legs ----------------------------------------------------------------------------------------------
// The rows the legs table shows: section headings and legs, for the chosen way in.
struct LegRow {
  int16_t leg;  // -1 a heading.
  uint8_t section;  // 0 the way in, 1 the final, 2 the missed approach, 3 fixes before the final not placed.
};
unsigned legRows(const approachpack::Airport& a, const approachpack::Approach& p, LegRow* out, unsigned capacity) {
  unsigned n = 0;
  auto add = [&](int16_t leg, uint8_t section) {
    if (n < capacity) out[n++] = LegRow{leg, section};
  };
  int transitions = p.flags & approachpack::Coded ? p.transitionCount : 0;
  int from = approachPage.from;
  if (from < transitions) {
    const approachpack::Transition& t = a.transitions[p.transitionFirst + from];
    add(-1, 0);
    for (unsigned i = 0; i < t.legCount; i++) add(int16_t(t.legFirst + i), 0);
  }
  // The plate's fixes before the final approach fix that could not be placed: by name and altitude, so the
  // pilot sees what the chart shows ahead of the final and that the panel does not fly it.
  if (unsigned before = p.flags & approachpack::Coded ? approachpack::unplacedCount(p) : 0) {
    add(-1, 3);
    for (unsigned i = before; i > 0; i--) add(int16_t(p.finalFirst - i), 3);
  }
  add(-1, 1);
  for (unsigned i = 0; i < p.finalCount; i++) add(int16_t(p.finalFirst + i), 1);
  if (p.missedCount) {
    add(-1, 2);
    for (unsigned i = 0; i < p.missedCount; i++) add(int16_t(p.finalFirst + p.finalCount + i), 2);
  }
  return n;
}
constexpr int legsTop = 104, legsPitch = 34, legsRowsPerPage = 10;
constexpr int legsCourseX = 440, legsDistX = 500, legsAltX = 596, legsNoteX = 614;  // The note keeps its room beside the page keys.
void legsHeader(int edge) {
  using namespace brief;
  label(left + 18, 88, "FIX", faint);
  label(legsCourseX, 88, "COURSE", faint, Right);
  label(legsDistX, 88, "NM", faint, Right);
  label(legsAltX, 88, "ALTITUDE", faint, Right);
  label(legsNoteX, 88, "NOTE", faint);
  rule(left + 12, edge, 96);
}
inline void roleChip(int x, int y, uint8_t roles) {
  const char* tag = brief::roleTag(roles);
  if (!*tag) return;
  int w = textWidth(b12, tag, 1.3f) + 10;
  fill(x + 8, y + 9, w, 18, roles & approachpack::FinalFix ? selectedFill : rgb(0x1A222C));
  label(x + 13, y + 22, tag, roles & approachpack::FinalFix ? ice : dim);
}
// An approach packed without a path: a Canadian one whose fixes were not all placed, or a US plate CIFP does
// not code. No legs, and exactly what is missing, as the pack recorded it. The Brief and Minimums tabs still
// hold what was read.
void notFlown(const approachpack::Airport& a, const approachpack::Approach& p, const char* tab) {
  using namespace brief;
  label(left + 18, 92, tab, dim);
  text(b15, left + 18, 124, p.runway < 0 ? "A circling approach: no final to fly." : "No path to fly.", ink);
  const char* missing = a.text(p.missing);
  wrapText(b13, left + 18, 152, width - 36, 19,
           *missing ? missing : "The plate's fixes could not be placed. Fly it as the chart shows, or with vectors from ATC.",
           dim, 12);
}
void legsTab(const approachpack::Airport& a, const approachpack::Approach& p) {
  using namespace approachpack;
  using namespace brief;
  ApproachPage& pg = approachPage;
  pane(left, 64, width, 408);
  if (!(p.flags & Coded)) {
    notFlown(a, p, "LEGS");
    return;
  }
  LegRow rows[160];
  unsigned count = legRows(a, p, rows, 160);
  int pages = int((count + legsRowsPerPage - 1) / legsRowsPerPage);
  // The page keys at the table's right edge, as on every list; the rows give them room.
  constexpr int pagerX = W - pagerW;
  int edge = pages > 1 ? pagerX : right;
  if (pg.legsPage >= pages) pg.legsPage = pages - 1;
  if (pg.legsPage < 0) pg.legsPage = 0;
  legsHeader(edge);
  constexpr int courseX = legsCourseX, distX = legsDistX, altX = legsAltX, noteX = legsNoteX;
  const float variation = airportVariation(a);
  for (int r = 0; r < legsRowsPerPage; r++) {
    unsigned i = unsigned(pg.legsPage * legsRowsPerPage + r);
    if (i >= count) break;
    int y = legsTop + r * legsPitch;
    const LegRow& row = rows[i];
    if (row.leg < 0) {
      const char* heading = row.section == 1 ? "FINAL" : row.section == 2 ? "MISSED APPROACH" : row.section == 3 ? "BEFORE THE FINAL" : joinName(a, p, pg.from);
      label(left + 18, y + 22, row.section == 0 ? fmt("WAY IN " DOT " %s", heading) : heading, row.section == 2 ? amber : row.section == 3 ? dim : ice);
      continue;
    }
    const Leg& l = a.legs[row.leg];
    uint16_t c = row.section == 2 ? amber : row.section == 3 ? dim : ink;
    char fix[7];
    name<6>(fix, l.fix);
    const char* action = legAction(l);
    int end;
    if (*action || !*fix) {
      end = text(b15s, left + 18, y + 22, *action ? action : "Point", c);
    } else {
      end = text(k19, left + 18, y + 23, fix, c);
    }
    roleChip(end, y, l.roles);
    // A leg from the fix before, track to fix or direct: its course and length worked out from the two fixes
    // where the coded leg gives none.
    const Leg* before = nullptr;
    for (int j = int(i) - 1; j >= 0 && !before; j--)
      if (rows[j].leg >= 0) before = &a.legs[rows[j].leg];
    bool between = before && isfinite(before->latitude) && isfinite(l.latitude) && (l.pathTerm == TF || l.pathTerm == DF || l.pathTerm == CF);
    DirectLeg d = between ? directLeg(before->latitude, before->longitude, l.latitude, l.longitude) : DirectLeg{0, NAN};
    float course = l.course10 >= 0 ? l.course10 / 10.f : between && d.nauticalMiles > .05 ? float(d.trueBearing) - variation : NAN;
    if (isfinite(course)) text(b15s, courseX, y + 22, fmt("%s" DEG, heading3(fmodf(course + 360, 360))), ink, Right);
    bool hold = l.pathTerm == HM || l.pathTerm == HA || l.pathTerm == HF;
    float nm = l.length10 && !hold ? l.length10 / 10.f : between && d.nauticalMiles > .05 ? float(d.nauticalMiles) : NAN;
    if (isfinite(nm)) text(b15s, distX, y + 22, fmt("%.1f", nm), ink, Right);
    legAltitude(b15s, altX, y + 22, l, c);
    char note[48];
    // Ahead of the final as flown: not placed, or placed with the fix after it not, so not joined through.
    if (row.section == 3) snprintf(note, sizeof(note), isfinite(l.latitude) ? "Not flown" : "Not placed");
    else legNote(note, sizeof(note), l);
    {
      Clip clip(noteX - 4, y, edge - noteX + 4, legsPitch);
      text(b13, noteX, y + 22, note, dim);
    }
    rule(left + 12, edge, y + legsPitch - 1, 2);
  }
  listPager(pagerX, headH, H, pg.legsPage, unsigned(pages), ApproachLegsPage);
}

// ---- Profile -------------------------------------------------------------------------------------------
void profileTab(const approachpack::Airport& a, const approachpack::Approach& p) {
  using namespace approachpack;
  using namespace brief;
  pane(left, 64, width, 282);
  ProfileFix fixes[profileCapacity];
  unsigned n = p.flags & Coded ? profileOf(a, p, fixes) : 0;
  const unsigned cat = approachCategory();
  approach::Minimums mins = approach::chooseMinimums(a, p, cat, flownVertically(p));
  const Runway* rw = runwayOf(a, p);
  float field = approachFieldFt(a, p);
  float threshold = rw ? rw->thresholdFt : field;
  float crossing = threshold + (p.tchFt ? p.tchFt : rw && rw->tchFt ? rw->tchFt : 50);
  float slope = p.pathAngle100 ? tanf(p.pathAngle100 / 100.f * .0174533f) * 6076.1f : 0;  // ft per NM.
  const approach::Procedure* built = p.flags & Coded ? builtFinal(a, unsigned(approachPage.selected)) : nullptr;
  bool advisory = false;
  bool vertical = flownVertically(p) && slope > 0;
  if (!(p.flags & Coded)) {
    notFlown(a, p, "PROFILE");
  } else if (n < 2) {
    label(left + 18, 92, "PROFILE", dim);
    text(b15, left + 18, 124, p.runway < 0 ? "A circling approach: no final to draw." : "No final to draw.", dim);
    text(b13, left + 18, 148, "The coded legs give fewer than two fixes on the final.", faint);
  } else {
    const int L = left + 40, R = right - 112, T = 136, G = 300;
    float farNm = fixes[0].nm * 1.04f + .3f;
    float top = -1e9f, low = isfinite(threshold) ? threshold : 0;
    for (unsigned i = 0; i < n; i++)
      if (fixes[i].alt1 != noAltitude) top = fmaxf(top, fixes[i].alt1);
    if (top < low + 500) top = low + 1500;
    top += (top - low) * .12f;
    low -= (top - low) * .08f;
    auto X = [&](float nm) { return R - nm / farNm * (R - L); };
    auto Y = [&](float ft) { return G - (ft - low) / (top - low) * (G - T); };
    // Ground at the touchdown zone, and the runway.
    float gy = Y(isfinite(threshold) ? threshold : low);
    fill(L - 20, int(gy), right - 12 - (L - 20), G + 34 - int(gy), rgb(0x10171F));
    span(L - 20, right - 12, int(gy), white, 6);
    fill(int(X(0)), int(gy) - 2, 36, 4, ink);
    // Where each fix is: its name over a dashed line, its distance under the ground.
    for (unsigned i = 0; i < n; i++) {
      const ProfileFix& f = fixes[i];
      int x = int(X(f.nm));
      for (int y = 108; y < int(gy); y += 8) fill(x, y, 1, 4, white, 6);
      bool faf = f.roles & FinalFix, map = f.roles & MissedPoint;
      textMid(b13s, x, 84, f.fix, faf ? ice : ink, Centre);
      if (faf || map) label(x, 104, faf ? "FAF" : "MAP", faf ? ice : dim, Centre);
      text(b12, x, int(gy) + 18, fmt("%.1f", f.nm), faint, Centre);
    }
    // The distances between fixes, along the ground.
    for (unsigned i = 0; i + 1 < n; i++) {
      float d = fixes[i].nm - fixes[i + 1].nm;
      if (X(fixes[i + 1].nm) - X(fixes[i].nm) > 44) text(b13, int((X(fixes[i].nm) + X(fixes[i + 1].nm)) / 2), int(gy) + 36,
                                                          fmt("%.1f NM", d), dim, Centre);
    }
    // The path: level to the final approach fix, then down the glidepath, or step by step to the minimums.
    float px = X(fixes[0].nm), py = Y(fixes[0].alt1 != noAltitude ? fixes[0].alt1 : top);
    int fafIndex = -1;
    for (unsigned i = 0; i < n; i++)
      if (fixes[i].roles & FinalFix) fafIndex = int(i);
    for (unsigned i = 1; i < n; i++) {
      const ProfileFix& f = fixes[i];
      if (vertical && int(i) > fafIndex && fafIndex >= 0) break;
      float alt = f.alt1 != noAltitude && !(f.roles & MissedPoint) ? f.alt1 : NAN;
      if (!isfinite(alt)) break;
      float x = X(f.nm), y = Y(alt);
      if (y > py + .5f) {
        float cut = fminf(X(fixes[i - 1].nm) + 26, x);  // Descend as the previous fix is passed.
        stroke(px, py, cut, y, 1.4f, navInk);
        stroke(cut, y, x, y, 1.4f, navInk);
      } else {
        stroke(px, py, x, y, 1.4f, navInk);
      }
      px = x;
      py = y;
    }
    float floorFt = isfinite(mins.altitudeFt) ? mins.altitudeFt : NAN;
    if (vertical) {
      // From where the path meets the altitude held, down to the threshold crossing height.
      float hold = (py - G) / -(G - T) * (top - low) + low;
      float meetNm = (hold - crossing) / slope;
      float mx = X(meetNm);
      if (mx > px) stroke(px, py, mx, py, 1.4f, navInk);
      stroke(fmaxf(mx, px), py, X(0), Y(crossing), 1.6f, navInk);
      if (isfinite(floorFt)) {
        float daNm = (floorFt - crossing) / slope;
        float dx = X(daNm), dy = Y(floorFt);
        dashed(int(L - 20), int(dx), int(dy), amber);
        circle(dx, dy, 3.5f, amber);
        text(b13s, int(L - 16), int(dy) - 6, fmt("DA %s", thousands(lroundf(floorFt))), amber);
      }
    } else if (isfinite(floorFt)) {
      float my = Y(floorFt);
      float mapX = X(0);
      float cut = fminf(px + 26, mapX);
      float hold = (py - G) / -(G - T) * (top - low) + low;
      if (slope > 0 && hold > floorFt && floorFt > crossing) {
        // What the panel flies: level to the descent path (the plate's angle, or the advisory 3 degrees), down
        // it to the MDA, and level there to the missed approach point. Drawn to scale, as the path to a DA is.
        float mx = fmaxf(X((hold - crossing) / slope), px);
        cut = fminf(fmaxf(X((floorFt - crossing) / slope), mx), mapX);
        if (mx > px) stroke(px, py, mx, py, 1.4f, navInk);
        stroke(mx, py, cut, my, 1.4f, navInk);
      } else {
        stroke(px, py, cut, my, 1.4f, navInk);  // No angle to draw: down as the fix is passed.
      }
      stroke(cut, my, mapX, my, 1.4f, navInk);
      dashed(int(L - 20), int(cut), int(my), amber);
      text(b13s, int(L - 16), int(my) - 6, fmt("MDA %s", thousands(lroundf(floorFt))), amber);
    }
    // Altitudes at the fixes, above the path.
    for (unsigned i = 0; i < n; i++) {
      const ProfileFix& f = fixes[i];
      if (f.alt1 == noAltitude || f.roles & MissedPoint) continue;
      int x = int(X(f.nm));
      Sense s = senseOf(f.kind);
      marked(b15s, x + (i == 0 ? 6 : 0), int(Y(f.alt1)) - 12, f.alt1, s == Between ? AtOrBelow : s, ink, i == 0 ? Left : Centre);
    }
    // The way out: a climb from the missed approach point, and what it climbs to.
    float startY = isfinite(floorFt) ? Y(floorFt) : Y(crossing);
    float x0 = X(0) + 6;
    dashedLine(x0, startY, right - 40, 120, 1.1f, amber);
    stroke(right - 40, 120, right - 48, 122, 1, amber);
    stroke(right - 40, 120, right - 44, 127, 1, amber);
    float climbTo = built ? missedAltitude(*built) : NAN;
    for (unsigned i = 0; i < p.missedCount; i++) {
      const Leg& l = a.legs[p.finalFirst + p.finalCount + i];
      if (l.altitude1 != noAltitude && !(l.altitude1 <= climbTo)) climbTo = l.altitude1;
    }
    if (isfinite(climbTo)) text(b15s, right - 30, 104, thousands(lroundf(climbTo)), amber, Right);
    label(right - 30, 84, "MISSED", amber, Right);
  }

  // Descent rate and time, by groundspeed.
  pane(left, 352, 330, 120);
  label(left + 18, 374, "GROUNDSPEED KT", faint);
  static const int speeds[] = {70, 90, 110, 130};
  float mapNm = p.fafToMap10 ? p.fafToMap10 / 10.f : NAN;
  if (!isfinite(mapNm))
    for (unsigned i = 0; i < n; i++)
      if (fixes[i].roles & FinalFix) mapNm = fixes[i].nm;
  for (int i = 0; i < 4; i++) text(b15s, left + 180 + i * 42, 374, fmt("%d", speeds[i]), dim, Right);
  label(left + 18, 402, advisory ? "FPM " DOT " 3" DEG " ADVISORY" : slope > 0 ? "FPM" : "FPM " DOT " NO PATH", advisory ? amber : faint);
  label(left + 18, 428, "FAF TO MAP", faint);
  for (int i = 0; i < 4; i++) {
    if (slope > 0) text(b15s, left + 180 + i * 42, 402, fmt("%ld", lroundf(speeds[i] * slope / 60 / 10) * 10), ink, Right);
    if (isfinite(mapNm)) {
      int s = int(lroundf(mapNm / speeds[i] * 3600));
      text(b15s, left + 180 + i * 42, 428, fmt("%d:%02d", s / 60, s % 60), ink, Right);
    }
  }
  if (shown.gs && shown.gsKt > 20) {
    float gs = shown.gsKt;
    const char* now = slope > 0 && isfinite(mapNm)
                          ? fmt("Now %ld kt: %ld fpm " DOT " %d:%02d", lroundf(gs), lroundf(gs * slope / 60 / 10) * 10,
                                int(lroundf(mapNm / gs * 3600)) / 60, int(lroundf(mapNm / gs * 3600)) % 60)
                      : slope > 0 ? fmt("Now %ld kt: %ld fpm", lroundf(gs), lroundf(gs * slope / 60 / 10) * 10)
                      : isfinite(mapNm) ? fmt("Now %ld kt: %d:%02d to the MAP", lroundf(gs), int(lroundf(mapNm / gs * 3600)) / 60,
                                              int(lroundf(mapNm / gs * 3600)) % 60)
                                        : "";
    text(b13s, left + 18, 458, now, gold);
  } else if (isfinite(mapNm)) {
    text(b13, left + 18, 458, fmt("FAF to MAP %.1f NM", mapNm), dim);
  }
  // The notes printed in the profile and the plan view.
  pane(left + 338, 352, width - 338, 120);
  label(left + 356, 374, "ON THE CHART", faint);
  const char* notes = a.text(p.chartNotes);
  if (!*notes) {
    text(b13, left + 356, 400, "No notes in the profile or plan view.", faint);
  } else {
    int y = 398;
    char one[200];
    for (const char* s = notes; *s && y < 470;) {
      const char* bar = strstr(s, " | ");
      size_t len = bar ? size_t(bar - s) : strlen(s);
      snprintf(one, sizeof(one), "%.*s", int(len < sizeof(one) - 1 ? len : sizeof(one) - 1), s);
      int lines = wrapText(b13, left + 356, y, width - 338 - 36, 17, one, ink, (470 - y) / 17);
      y += lines * 17 + 4;
      s = bar ? bar + 3 : s + len;
    }
  }
}

// ---- Minimums ------------------------------------------------------------------------------------------
void minimumsTab(const approachpack::Airport& a, const approachpack::Approach& p) {
  using namespace approachpack;
  using namespace brief;
  const unsigned cat = approachCategory();
  unsigned lines = p.minimumCount > 6 ? 6 : p.minimumCount;
  int tableH = lines ? 48 + int(lines) * 44 : 80;
  pane(left, 64, width, tableH);
  const int col0 = left + 196, colW = (right - 12 - col0) / 4;
  // This aircraft's column, in gold.
  fill(col0 + int(cat) * colW + 2, headH + 1, colW - 4, 64 + tableH + 3 - headH - 1, gold, 3);
  fill(col0 + int(cat) * colW + 2, 64 + tableH, colW - 4, 2, gold);
  label(left + 18, 92, "LINE", faint);
  for (int c = 0; c < 4; c++)
    label(col0 + c * colW + colW / 2, 92, fmt("CAT %c", 'A' + c), c == int(cat) ? gold : faint, Centre);
  if (!lines) text(b15, left + 18, 130, p.flags & Briefed ? "No minimums read off the plate." : "No plate on the card: minimums unknown.", amber);
  for (unsigned i = 0; i < lines; i++) {
    const Minimum& m = a.minimums[p.minimumFirst + i];
    int y = 104 + int(i) * 44;
    rule(left + 12, right - 12, y, 2);
    {
      Clip c(left + 12, y + 2, col0 - left - 16, 42);
      text(b15s, left + 18, y + 22, a.text(m.label), ink);
      bool circling = strstr(a.text(m.label), "CIRCL") != nullptr;
      int end = label(left + 18, y + 38, m.kind ? "MDA" : "DA", dim);
      label(end + 6, y + 38, circling ? DOT " VIS " DOT " HAA" : DOT " VIS " DOT " HAT", faint);
    }
    for (unsigned c = 0; c < 4; c++) {
      LineValue v = lineValue(a, p, m, c);
      int cx = col0 + int(c) * colW + colW / 2;
      uint16_t ink2 = c == cat ? ink : dim;
      if (v.altitude < 0) {
        text(b15s, cx, y + 24, "NA", faint, Centre);
      } else if (v.altitude == 0) {
        text(b15s, cx, y + 24, DASH, faint, Centre);
      } else {
        text(c == cat ? b20 : b15s, cx, y + 24, thousands(v.altitude), ink2, Centre);
        bool circling = strstr(a.text(m.label), "CIRCL") != nullptr;
        const char* vis = *v.visibility ? (strstr(v.visibility, "RVR") ? v.visibility : fmt("%s SM", v.visibility)) : "";
        (void)circling;
        text(b12, cx, y + 39, fmt("%s%s%s", vis, v.height >= 0 && *vis ? " " DOT " " : "", v.height >= 0 ? fmt("%d", v.height) : ""),
             c == cat ? dim : faint, Centre);
      }
    }
  }
  // What qualifies them.
  int top = 64 + tableH + 8;
  pane(left, top, width, 472 - top);
  int y = top + 24;
  char flags[120] = "";
  auto add = [&](const char* s) { snprintf(flags + strlen(flags), sizeof(flags) - strlen(flags), "%s%s", *flags ? "   " : "", s); };
  if (p.chartFlags & AlternateNa) add("Alternate NA");
  else if (p.chartFlags & AlternateNonstandard) add("Alternate minimums nonstandard");
  if (p.chartFlags & TakeoffNonstandard) add("Takeoff minimums nonstandard");
  if (p.coldTemperatureC != 127) add(fmt("Cold temperature airport %d" DEG "C", int(p.coldTemperatureC)));
  label(left + 18, y, "NOTES", faint);
  if (*flags) text(b13s, left + 90, y, flags, amber);
  const char* notes = a.text(p.notes);
  int room = (472 - 12 - (y + 22)) / 18 + 1;
  if (room > 0) wrapText(b15, left + 18, y + 24, width - 36, 18, *notes ? notes : "None on the plate.", *notes ? ink : faint, room);
}

// ---- Missed --------------------------------------------------------------------------------------------
// The hold, north up: the inbound leg ending at the fix, the turns on the side the procedure says.
void drawHold(int cx, int cy, const approachpack::Leg& l) {
  using namespace brief;
  float course = l.course10 / 10.f * .0174533f;
  float ux = sinf(course), uy = -cosf(course);  // Inbound, on the screen.
  float side = l.roles & approachpack::TurnLeft ? -1.f : 1.f;
  float rx = -uy * side, ry = ux * side;  // Toward the outbound leg.
  const float len = 92, r = 26;
  float fx = cx + ux * len / 2 - rx * r, fy = cy + uy * len / 2 - ry * r;  // The fix.
  float ax = fx - ux * len, ay = fy - uy * len;
  auto bearing = [](float x, float y) { return atan2f(x, -y) * 57.29578f; };
  stroke(ax, ay, fx, fy, 1.6f, amber);
  stroke(ax + 2 * r * rx, ay + 2 * r * ry, fx + 2 * r * rx, fy + 2 * r * ry, 1.1f, amber);
  float a1 = bearing(ux, uy);
  arc(fx + rx * r, fy + ry * r, r, a1 - 90, a1 + 90, 1.1f, amber);
  arc(ax + rx * r, ay + ry * r, r, a1 + 90, a1 + 270, 1.1f, amber);
  // An arrow on the inbound leg, and the fix.
  float mx = (ax + fx) / 2, my = (ay + fy) / 2;
  stroke(mx, my, mx - ux * 7 + rx * 5, my - uy * 7 + ry * 5, 1.1f, amber);
  stroke(mx, my, mx - ux * 7 - rx * 5, my - uy * 7 - ry * 5, 1.1f, amber);
  const float tri[] = {fx, fy - 6, fx + 5.5f, fy + 4, fx - 5.5f, fy + 4};
  polygon(tri, 3, ink);
}
void missedTab(const approachpack::Airport& a, const approachpack::Approach& p) {
  using namespace approachpack;
  using namespace brief;
  pane(left, 64, width, 136);
  label(left + 18, 88, "MISSED APPROACH", amber);
  if (p.climbFtPerNm) label(right - 18, 88, fmt("CLIMB %u FT/NM", unsigned(p.climbFtPerNm)), amber, Right);
  const char* missed = a.text(p.missedText);
  wrapText(b20, left + 18, 116, width - 36, 26,
           *missed          ? missed
           : p.missedCount ? "Not read off the plate. Fly the coded steps below."
                           : "Not read off the plate. Brief the missed approach from the chart.",
           *missed ? ink : p.missedCount ? dim : amber, 3);
  pane(left, 208, width, 264);
  label(left + 18, 230, "STEP BY STEP", faint);
  const Leg* hold = nullptr;
  int y = 258;
  for (unsigned i = 0; i < p.missedCount && y < 462; i++) {
    const Leg& l = a.legs[p.finalFirst + p.finalCount + i];
    if (l.pathTerm == HM || l.pathTerm == HA || l.pathTerm == HF) hold = &l;
    char fix[7];
    name<6>(fix, l.fix);
    const char* action = legAction(l);
    text(b15, left + 18, y, fmt("%u", i + 1), faint);
    int end = text(b15s, left + 40, y,
                   *action ? action
                   : hold == &l ? fmt("Hold at %s", fix)
                   : *fix ? (l.pathTerm == DF ? fmt("Direct %s", fix) : fmt("To %s", fix)) : "Point", ink);
    char words[48] = "";
    if (l.course10 >= 0) snprintf(words, sizeof(words), "%s" DEG, heading3(l.course10 / 10.f));
    if (*words) end = text(b15s, end + 10, y, words, dim);
    if (l.altitude1 != noAltitude) {
      Sense s = senseOf(l.altitudeKind);
      end = text(b13, end + 12, y, s == AtOrAbove ? "at or above" : s == AtOrBelow ? "at or below" : "at", dim);
      marked(b15s, end + 6, y, l.altitude1, s == Between ? AtOrBelow : s, ink);
    }
    char note[48];
    legNote(note, sizeof(note), l);
    if (*note) text(b13, left + 40, y + 17, note, dim);
    y += *note ? 40 : 30;
  }
  if (!p.missedCount)
    wrapText(b15, left + 18, 258, width - 36, 21,
             !(p.flags & Coded) && *a.text(p.missing) ? a.text(p.missing)
             : *missed                                ? "No coded steps: fly the words above."
                                                      : "No coded steps for this approach.",
             dim, 5);
  if (hold) {
    const int cx = right - 110, cy = 330;
    fill(right - 222, 222, 1, 236, white, 3);
    drawHold(cx, cy, *hold);
    char fix[7];
    name<6>(fix, hold->fix);
    text(b15s, right - 206, 244, fix, ink);
    text(b13, right - 206, 262, fmt("%s" DEG " inbound " DOT " %s", heading3(hold->course10 / 10.f), hold->roles & TurnLeft ? "left" : "right"),
         dim);
    if (hold->length10) text(b13, right - 206, 448, timedHold(*hold) ? fmt("%g minute legs", hold->length10 / 10.f)
                                                                       : fmt("%g NM legs", hold->length10 / 10.f), dim);
    if (hold->altitude1 != noAltitude) marked(b15s, right - 18, 448, hold->altitude1, senseOf(hold->altitudeKind), ink, Right);
  }
}

// ---- Airport -------------------------------------------------------------------------------------------
void airportTab(const approachpack::Airport& a, const approachpack::Approach& p) {
  using namespace approachpack;
  using namespace brief;
  const PackAirport& e = a.entry();
  pane(left, 64, 352, 408);
  label(left + 18, 88, "RUNWAYS", faint);
  text(b13, left + 334, 88, fmt("Field %s ft", thousands(e.elevationFt)), dim, Right);
  // The approach's runway first, then the others: as many as fit.
  int y = 104;
  int order[24], count = 0;
  if (p.runway >= 0) order[count++] = p.runway;
  for (int i = 0; i < int(a.block->runways) && count < 24; i++)
    if (i != p.runway) order[count++] = i;
  for (int k = 0; k < count && y + 70 <= 468; k++) {
    const Runway& r = a.runways[order[k]];
    bool mine = order[k] == p.runway;
    if (k) rule(left + 12, left + 340, y - 4, 2);
    text(k19, left + 18, y + 20, runwayName(r), mine ? ice : ink);
    const char* size = r.lengthFt ? (r.widthFt ? fmt("%s " "\xC3\x97" " %u ft", thousands(r.lengthFt), unsigned(r.widthFt))
                                               : fmt("%s ft", thousands(r.lengthFt)))
                                  : "";
    {
      Clip c(left + 64, y, 276, 26);
      text(b15s, left + 64, y + 20, fmt("%s%s%s", size, *size && r.surface ? "  " : "", surfaceName(r.surface)), ink);
    }
    char lights[48];
    lightsWords(lights, sizeof(lights), r.lights);
    const char* als = a.text(r.approachLights);
    const char* vgsi = a.text(r.vgsi);
    char line[96];
    char landing[20] = "";
    if (r.landingFt && r.landingFt < r.lengthFt) snprintf(landing, sizeof(landing), "LDA %s  ", thousands(r.landingFt));
    snprintf(line, sizeof(line), "%s%s%s%s%s%s", landing, r.tdzeFt != -32768 ? fmt("TDZE %d", int(r.tdzeFt)) : "",
             *als ? "  " : "", als, *vgsi ? "  " : "", *vgsi ? (r.vgsiAngle100 ? fmt("%s %.2f" DEG, vgsi, r.vgsiAngle100 / 100.f) : vgsi) : "");
    {
      Clip c(left + 18, y + 26, 322, 40);
      text(b13, left + 18, y + 42, line, dim);
      text(b13, left + 18, y + 60, *lights ? lights : "Lights unknown", *lights ? dim : faint);
    }
    y += 74;
  }
  pane(left + 360, 64, width - 360, 408);
  label(left + 378, 88, "FREQUENCIES", faint);
  Comm list[14];
  unsigned n = comms(a, p, list, 14, true);
  for (unsigned i = 0; i < n; i++) {
    int ry = 116 + int(i) * 25;
    if (ry > 462) break;
    // The frequency is whole; a long name gives way to it.
    char both[24];
    snprintf(both, sizeof(both), "%s", list[i].khz2 ? fmt("%s  %s", mhz(list[i].khz), mhz(list[i].khz2)) : mhz(list[i].khz));
    textFit(b13, left + 378, ry, right - 18 - textWidth(b15s, both) - 14 - (left + 378),
            *list[i].name ? commName(list[i].name) : commLabel(list[i].kind), list[i].kind == Atis ? ice : dim);
    text(b15s, right - 18, ry, both, ink, Right);
  }
  if (!n) text(b13, left + 378, 116, "None on file.", faint);
}

void drawApproachDetail() {
  ApproachPage& pg = approachPage;
  const approachpack::Airport& a = browsed;
  if (pg.selected < 0 || pg.selected >= int(a.block->approaches)) {
    pg.view = AirportApproaches;
    return;
  }
  const approachpack::Approach& p = a.approaches[pg.selected];
  approachRail(a, p, unsigned(pg.selected));
  approachTitle(a, p);
  switch (pg.tab) {
    case LegsTab: legsTab(a, p); break;
    case ProfileTab: profileTab(a, p); break;
    case MinimumsTab: minimumsTab(a, p); break;
    case MissedTab: missedTab(a, p); break;
    case AirportTab: airportTab(a, p); break;
    default: briefTab(a, p);
  }
}
