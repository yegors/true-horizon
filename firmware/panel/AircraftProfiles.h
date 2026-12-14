#pragma once
// Which aircraft profile is flown, the ones there are to choose from, and what the pilot changed in
// each (Settings, Aircraft). The profiles themselves are AircraftData.h's: the firmware's own, and
// any in the card's aircraft/ folder.
//
// Kept on the panel (nvs), so the aircraft is right from power-on, before the card is read:
//   ac_sel      the id of the profile flown
//   ac_card     that profile whole, when it is one of the card's: it is flown as it was chosen until
//               the card holds a changed file of the same name, which is then taken
//   ae<crc32>   one profile's changes, under a key from its id: its figures as the pilot set them,
//               and its call sign
// A panel from before the profiles had one aircraft's figures and call sign ("aircraft",
// "callsign"): they become the first profile's changes.
//
// The nvs is written only from setup() and the loop, whose stacks are in internal memory: the card's
// task, whose stack is in PSRAM, only reads the files and leaves what it found for the loop (tick).
#include <dirent.h>

namespace profiles {
// One profile's changes.
struct Edits {
  char id[aircraftIdLength];
  uint8_t version = 1;
  bool figuresSet = false;  // The figures are the pilot's, not the file's.
  AircraftProfile figures{};
  char callSign[callSignLength + 1] = "";
};
inline void editKey(const char* id, char (&key)[12]) {
  snprintf(key, sizeof(key), "ae%08lx", (unsigned long)aircraftfile::crc32(id, strlen(id)));
}

// One of the card's aircraft/ files, as the card's task read it.
struct CardFile {
  AircraftData data;
  bool usable = false;
  char file[28] = "";
  char why[96] = "";
};
constexpr unsigned cardMost = 8, cardFileMost = 8192;
// What the card's task found, in two buffers so the loop never reads one half written. `cardSerial`
// counts the reads: the loop takes the newest when it changes.
inline CardFile* cardSets[2] = {nullptr, nullptr};
inline unsigned cardCounts[2] = {0, 0};
inline uint32_t cardSerial = 0;
inline const char* cardRoot = nullptr;  // Where the card was read from, for the page: none until it is.

// What the Aircraft page offers: the firmware's profiles, then the card's, then the one flown if the
// card that it came from is not in. Built by the loop.
struct Entry {
  char id[aircraftIdLength];
  char shortName[12];
  char callSign[callSignLength + 1];
  char file[28];   // The card's file, or empty.
  char why[96];    // Why a card file is not flown, or empty.
  bool usable;
};
constexpr unsigned entriesMost = 2 + cardMost + 1;
inline Entry entries[entriesMost];
inline unsigned entryCount = 0;
inline uint32_t seenSerial = 0;
inline AircraftData* spare = nullptr;  // The buffer the next profile is made in, then swapped for the flown.
inline bool storageError = false;

inline bool readEdits(const char* id, Edits& e) {
  char key[12];
  editKey(id, key);
  if (!prefsReady || prefs.getBytesLength(key) != sizeof(Edits) || prefs.getBytes(key, &e, sizeof(Edits)) != sizeof(Edits))
    return false;
  e.id[sizeof(e.id) - 1] = 0;
  e.callSign[callSignLength] = 0;
  if (strcmp(e.id, id) || e.version != 1) return false;  // Another profile's, whose id shares the key.
  if (!validCallSign(e.callSign)) e.callSign[0] = 0;
  if (e.figuresSet && !e.figures.sane()) e.figuresSet = false;
  return true;
}
// The call sign a profile shows: the pilot's, or its file's.
inline void callSignOf(const AircraftData& a, char (&out)[callSignLength + 1]) {
  Edits e;
  const char* s = readEdits(a.id, e) ? e.callSign : validCallSign(a.callSign) ? a.callSign : "";
  snprintf(out, sizeof(out), "%s", s);
}

inline void addEntry(const AircraftData& a, const char* file, const char* why, bool usable) {
  if (entryCount == entriesMost) return;
  Entry& e = entries[entryCount++];
  snprintf(e.id, sizeof(e.id), "%s", a.id);
  snprintf(e.shortName, sizeof(e.shortName), "%s", usable ? a.shortName : file);
  e.callSign[0] = 0;
  if (usable) callSignOf(a, e.callSign);
  snprintf(e.file, sizeof(e.file), "%s", file);
  snprintf(e.why, sizeof(e.why), "%s", why);
  e.usable = usable;
}
inline void listEntries() {
  entryCount = 0;
  AircraftData* a = psram::make<AircraftData>();
  if (!a) return;
  for (unsigned i = 0; i < builtinaircraft::count; i++)
    if (builtinAircraft(i, *a)) addEntry(*a, "", "", true);
  unsigned slot = seenSerial & 1, count = seenSerial ? cardCounts[slot] : 0;
  bool flownListed = !flownAircraft->fromCard;
  for (unsigned i = 0; i < count; i++) {
    const CardFile& f = cardSets[slot][i];
    addEntry(f.data, f.file, f.why, f.usable);
    flownListed |= f.usable && !strcmp(f.data.id, flownAircraft->id);
  }
  if (!flownListed) addEntry(*flownAircraft, "", "", true);  // Chosen from a card that is not in.
  free(a);
}

// The figures and call sign flown: the profile's, with the pilot's changes over them.
inline void applyEdits() {
  aircraft = flownAircraft->figures;
  Edits e;
  bool kept = readEdits(flownAircraft->id, e);
  if (kept && e.figuresSet) aircraft = e.figures;
  snprintf(callSign, sizeof(callSign), "%s", kept ? e.callSign : validCallSign(flownAircraft->callSign) ? flownAircraft->callSign : "");
  aircraftUnsaved = false;
}
// The profile flown becomes this one: made in the spare buffer and swapped in whole, so a task that is
// reading the tables meanwhile reads the old profile's, not half of each.
inline void fly(const AircraftData& a) {
  if (!spare) spare = psram::make<AircraftData>();
  if (!spare) return;
  *spare = a;
  AircraftData* old = flownAircraft;
  __atomic_store_n(&flownAircraft, spare, __ATOMIC_RELEASE);
  spare = old;
  applyEdits();
  fitSimulator();
}

// The pilot's changes to the profile flown, kept: none at all when the figures are the file's and the call
// sign is too.
inline void storeEdits() {
  aircraftUnsaved = false;
  Edits e;
  snprintf(e.id, sizeof(e.id), "%s", flownAircraft->id);
  e.figuresSet = memcmp(&aircraft, &flownAircraft->figures, sizeof(aircraft)) != 0;
  e.figures = aircraft;
  snprintf(e.callSign, sizeof(e.callSign), "%s", callSign);
  char key[12];
  editKey(e.id, key);
  if (!prefsReady) {
    storageError = true;
    return;
  }
  if (!e.figuresSet && !strcmp(callSign, validCallSign(flownAircraft->callSign) ? flownAircraft->callSign : "")) {
    if (prefs.getBytesLength(key)) prefs.remove(key);
    storageError = false;
  } else
    storageError = prefs.putBytes(key, &e, sizeof(e)) != sizeof(e);
  for (unsigned i = 0; i < entryCount; i++)
    if (!strcmp(entries[i].id, e.id)) snprintf(entries[i].callSign, sizeof(entries[i].callSign), "%s", callSign);
}

inline const CardFile* cardFile(const char* id) {
  if (!seenSerial) return nullptr;
  unsigned slot = seenSerial & 1;
  for (unsigned i = 0; i < cardCounts[slot]; i++)
    if (cardSets[slot][i].usable && !strcmp(cardSets[slot][i].data.id, id)) return &cardSets[slot][i];
  return nullptr;
}
inline bool builtinIndex(const char* id, unsigned& index) {
  for (unsigned i = 0; i < builtinaircraft::count; i++) {
    char want[aircraftIdLength];
    snprintf(want, sizeof(want), "fw:%s", builtinaircraft::files[i].id);
    if (!strcmp(want, id)) return index = i, true;
  }
  return false;
}

// Choose the profile with this id: the firmware's, or one the card has.
inline bool choose(const char* id) {
  if (aircraftUnsaved) storeEdits();  // The last profile's changes first.
  AircraftData* a = psram::make<AircraftData>();
  if (!a) return false;
  unsigned i;
  bool found = false;
  if (builtinIndex(id, i))
    found = builtinAircraft(i, *a);
  else if (const CardFile* f = cardFile(id)) {
    *a = f->data;
    found = true;
    if (prefsReady) prefs.putBytes("ac_card", a, sizeof(*a));
  }
  if (found) {
    fly(*a);
    char sel[aircraftIdLength] = "";
    snprintf(sel, sizeof(sel), "%s", id);
    if (prefsReady) storageError = prefs.putBytes("ac_sel", sel, sizeof(sel)) != sizeof(sel);
    logNote("PANEL AIRCRAFT %s: %s%s%s", flownAircraft->id, flownAircraft->name, *callSign ? " " : "", callSign);
    listEntries();
  }
  free(a);
  return found;
}

// At power-on, from setup(): the profile flown last time and its changes. A panel from before the
// profiles keeps its figures and call sign as the first profile's changes.
inline void load() {
  psram::rehome(flownAircraft);
  AircraftData* a = psram::make<AircraftData>();
  if (!a) return;
  char sel[aircraftIdLength] = "";
  if (prefsReady && prefs.getBytesLength("ac_sel") == sizeof(sel)) prefs.getBytes("ac_sel", sel, sizeof(sel));
  sel[sizeof(sel) - 1] = 0;
  builtinAircraft(0, *a);
  if (!*sel && prefsReady && (prefs.getBytesLength("aircraft") || prefs.getBytesLength("callsign"))) {
    Edits e;
    snprintf(e.id, sizeof(e.id), "%s", a->id);
    e.figures = a->figures;
    size_t n = prefs.getBytesLength("aircraft");
    if (n == sizeof(AircraftProfile) || n == aircraftBytesBeforeFlc || n == aircraftBytesBeforeGlide ||
        n == aircraftBytesBeforeSpeeds) {
      AircraftProfile stored = a->figures;  // An older layout keeps the profile's for what it lacks.
      prefs.getBytes("aircraft", &stored, n);
      if (stored.sane()) e.figures = stored;
    }
    e.figuresSet = memcmp(&e.figures, &a->figures, sizeof(e.figures)) != 0;
    if (prefs.getBytesLength("callsign") == sizeof(e.callSign)) {
      prefs.getBytes("callsign", e.callSign, sizeof(e.callSign));
      e.callSign[callSignLength] = 0;
      if (!validCallSign(e.callSign)) e.callSign[0] = 0;
    }
    char key[12];
    editKey(e.id, key);
    if (prefs.putBytes(key, &e, sizeof(e)) == sizeof(e) && prefs.putBytes("ac_sel", a->id, sizeof(a->id)) == sizeof(a->id)) {
      prefs.remove("aircraft");
      prefs.remove("callsign");
      logNote("PANEL AIRCRAFT the figures and call sign kept before profiles are now %s's", a->shortName);
    }
    snprintf(sel, sizeof(sel), "%s", a->id);
  }
  unsigned i;
  bool card = false;
  if (*sel && builtinIndex(sel, i))
    builtinAircraft(i, *a);
  else if (*sel && prefsReady && prefs.getBytesLength("ac_card") == sizeof(AircraftData)) {
    prefs.getBytes("ac_card", a, sizeof(AircraftData));
    a->id[sizeof(a->id) - 1] = a->name[sizeof(a->name) - 1] = a->shortName[sizeof(a->shortName) - 1] = 0;
    card = !strcmp(a->id, sel) && a->fromCard && a->figures.sane() && a->climbRows >= 2 && a->climbRows <= aircraftTableRows &&
           a->landingRows >= 2 && a->landingRows <= aircraftTableRows && a->massKg > 0 && a->wingAreaM2 > 0 && a->powerKw > 0;
    if (!card) {
      logNote("PANEL AIRCRAFT %s is not kept whole: flying the firmware's first", sel);
      builtinAircraft(0, *a);
    }
  } else if (*sel)
    builtinAircraft(0, *a);
  fly(*a);
  free(a);
  listEntries();
  logNote("PANEL AIRCRAFT %s: %s%s%s", flownAircraft->id, flownAircraft->name, *callSign ? " " : "", callSign);
}

// Reads the card's aircraft/ folder: from the card's task, once the card is mounted. Only reads: what it
// found is the loop's to use (tick).
inline void scan(const char* root) {
  unsigned slot = (cardSerial + 1) & 1;
  if (!cardSets[slot]) cardSets[slot] = psram::makeArray<CardFile>(cardMost);
  char* text = static_cast<char*>(psram::take(cardFileMost + 1));
  if (!cardSets[slot] || !text) {
    free(text);
    return;
  }
  char folder[64];
  snprintf(folder, sizeof(folder), "%s/aircraft", root);
  // The files' names first, sorted, so the strip keeps one order whatever order the folder has them in.
  char names[cardMost + 1][28];
  unsigned found = 0;
  if (DIR* d = opendir(folder)) {
    while (dirent* e = readdir(d)) {
      size_t len = strlen(e->d_name);
      if (len < 5 || len >= sizeof(names[0]) || strcasecmp(e->d_name + len - 4, ".txt") || e->d_name[0] == '.') continue;
      if (found == cardMost + 1) break;
      snprintf(names[found++], sizeof(names[0]), "%s", e->d_name);
    }
    closedir(d);
  }
  qsort(names, found, sizeof(names[0]), [](const void* a, const void* b) {
    return strcasecmp(static_cast<const char*>(a), static_cast<const char*>(b));
  });
  if (found > cardMost) {
    logNote("PANEL AIRCRAFT card: more than %u profiles, %s and after left out", cardMost, names[cardMost]);
    found = cardMost;
  }
  unsigned n = 0;
  for (unsigned k = 0; k < found; k++) {
    const char* name = names[k];
    size_t len = strlen(name);
    CardFile& f = cardSets[slot][n++];
    f = CardFile{};
    snprintf(f.file, sizeof(f.file), "%s", name);
    char path[128], id[aircraftIdLength];
    snprintf(path, sizeof(path), "%s/%s", folder, name);
    snprintf(id, sizeof(id), "sd:%.*s", int(len - 4), name);
    size_t got = 0;
    bool whole = false;
    if (FILE* in = fopen(path, "rb")) {
      got = fread(text, 1, cardFileMost + 1, in);
      whole = got <= cardFileMost;
      fclose(in);
    }
    if (!whole)
      snprintf(f.why, sizeof(f.why), "%s", got ? "Longer than 8 KB" : "Could not be read");
    else if (aircraftfile::parse(text, got, id, f.data, f.why, sizeof(f.why))) {
      f.usable = true;
      f.data.fromCard = true;
    }
    logNote("PANEL AIRCRAFT card %s: %s", f.file, f.usable ? f.data.name : f.why);
  }
  free(text);
  cardCounts[slot] = n;
  cardRoot = root;
  __atomic_store_n(&cardSerial, cardSerial + 1, __ATOMIC_RELEASE);
}

// Once a loop: what the card's task found, taken. The card profile flown is read again if its file changed.
inline void tick() {
  uint32_t serial = __atomic_load_n(&cardSerial, __ATOMIC_ACQUIRE);
  if (serial == seenSerial) return;
  seenSerial = serial;
  if (flownAircraft->fromCard)
    if (const CardFile* f = cardFile(flownAircraft->id))
      if (f->data.crc != flownAircraft->crc) {
        if (aircraftUnsaved) storeEdits();
        fly(f->data);
        if (prefsReady) prefs.putBytes("ac_card", flownAircraft, sizeof(AircraftData));
        logNote("PANEL AIRCRAFT %s read again: its file changed", flownAircraft->id);
      }
  listEntries();
}
}  // namespace profiles
