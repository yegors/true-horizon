#pragma once
// USB disk: the SD card handed to a computer as a removable drive, on the ground only. This
// part is the state every card user watches and the page the panel shows meanwhile; the desktop
// renderer draws it too. The USB side and the hand-over are in UsbDisk.h, on the panel only.
//
// The panel and the computer never use the card at once. Asked for from Settings -> Blackbox,
// the panel first has every card user let go (`closing`): the blackbox writer closes its file
// and parks, the terrain reader parks, uploads stop. Only then is the card's file system taken
// off and its sectors offered to the computer. Ejecting it there, unplugging the cable or
// cancelling before the computer has looked restarts the panel, which mounts the card afresh
// and reads every file on it again: the files the readers had open may be new.

namespace usbdisk {
enum Phase : uint8_t {
  Off,      // The panel owns the card.
  Closing,  // Every card user is letting go of it.
  Serving,  // The computer may read and write it; the panel does not touch it.
  Leaving,  // Ejected, unplugged or cancelled: the panel restarts.
};
volatile Phase phase = Off;
volatile bool requested = false;   // Settings asked for it; UsbDisk.h starts it.
volatile bool cancelled = false;   // The Cancel key, before the computer has looked.
volatile bool closing = false;     // Card users: let go of the card and stay away from it.
volatile bool cardMounted = false; // The panel's file system is on the card (TerrainCard.h).
// Seen by the parked card users, in the hand-over.
volatile bool blackboxParked = false, terrainParked = false;
// What the computer has done, for the page.
volatile bool hostSeen = false;  // It has read the card.
volatile uint64_t bytesRead = 0, bytesWritten = 0;
const char* leavingReason = "";

// On the ground only: airspeed, where there is any, under 30 kt, and GPS ground speed, where
// there is a fix, under 20 kt, and a card in the panel.
inline bool allowed(bool ias, float iasKt, bool gs, float gsKt) {
  return cardMounted && phase == Off && (!ias || iasKt < 30) && (!gs || gsKt < 20);
}
}  // namespace usbdisk

inline const char* diskAmount(uint64_t bytes) {
  if (bytes >= 1000000000ull) return fmt("%.2f GB", bytes / 1e9);
  if (bytes >= 1000000) return fmt("%.1f MB", bytes / 1e6);
  return fmt("%lu KB", (unsigned long)((bytes + 999) / 1000));
}

// The whole screen while the card is with the computer. Nothing else is drawn or touchable.
void drawUsbDisk() {
  using namespace usbdisk;
  targetCount = 0;
  backdrop();
  int cx = W / 2;
  text(k29, cx, 176, "USB DISK", ink, Centre, 3.f);
  text(b15, cx, 214, "Eject it on the computer to return.", dim, Centre);
  const char* status;
  uint16_t c = dim;
  switch (phase) {
    case Closing: status = "Closing the card"; break;
    case Leaving: status = fmt("%s " DOT " restarting", leavingReason); break;
    default:
      if (hostSeen) {
        status = fmt("With the computer " DOT " %s read " DOT " %s written", diskAmount(bytesRead), diskAmount(bytesWritten));
        c = good;
      } else
        status = "Waiting for a computer on the USB 2.0 socket";
  }
  int w = textWidth(b13s, status);
  text(b13s, cx - w / 2 + 6, 266, status, c);
  statusDot(cx - w / 2 - 6, 262, c);
  if (phase == Serving && !hostSeen) key(cx - 80, 312, 160, 48, "Cancel", UsbDiskCancel);
  text(b12, cx, 452, "Flight display, terrain and blackbox paused until the panel restarts", faint, Centre);
}

// The nav data from the card going into the panel's flash (NavDataInstall.h): at a start on the
// ground, for under a minute, and then the panel restarts with it. Nothing else is drawn or touchable.
void drawNavInstall() {
  using namespace navinstall;
  targetCount = 0;
  backdrop();
  int cx = W / 2;
  text(k29, cx, 176, "NAV DATA", ink, Centre, 3.f);
  text(b15, cx, 214, fmt("%s " DOT " %s, from the card", navinstall::cardSet.region, navinstall::cardSet.airportsDate), dim, Centre);
  bool restarting = phase == Restarting;
  const char* status = restarting ? "Installed " DOT " restarting" : written ? "Writing it into the panel" : "Reading the card";
  uint16_t c = restarting ? good : dim;
  int w = textWidth(b13s, status);
  text(b13s, cx - w / 2 + 6, 266, status, c);
  statusDot(cx - w / 2 - 6, 262, c);
  constexpr int barW = 320, barH = 6;
  fill(cx - barW / 2, 290, barW, barH, keyFill);
  if (toWrite) fill(cx - barW / 2, 290, int(int64_t(barW) * written / toWrite), barH, restarting ? good : ice);
  text(b12, cx, 452, "Flight display paused until the panel restarts with it", faint, Centre);
}
