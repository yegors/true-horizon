#pragma once
// Settings, Phone: the code the True Horizon app scans to pair with this panel; the network, the
// password and the pairing key behind it, for typing by hand when the camera cannot be used; the
// phone that is paired, and how the link is doing (docs/systems/phone-link.md).

// The pairing's code, made once for each password.
struct PhoneCode {
  qr::Code code;
  uint32_t generation = 0;  // The pairing it was made for. 0: none yet.
};
PhoneCode phoneCode;

// A code a camera can read from a seat: dark on a white card, with the clear border a reader
// needs. `module` is one square of the code, in pixels.
constexpr int phoneCodeModule = 7, phoneCodeSide = (qr::size + 2 * qr::quiet) * phoneCodeModule;
void drawPhoneCode(const qr::Code& code, int x, int y) {
  constexpr int m = phoneCodeModule;
  fill(x, y, phoneCodeSide, phoneCodeSide, white);
  int left = x + qr::quiet * m, top = y + qr::quiet * m;
  for (int row = 0; row < qr::size; row++)
    for (int column = 0; column < qr::size; column++) {
      if (!code.dark(column, row)) continue;
      int first = column;
      while (column + 1 < qr::size && code.dark(column + 1, row)) column++;
      fill(left + first * m, top + row * m, (column - first + 1) * m, m, night);
    }
}

// The Forget key, confirmed: a new password and secret, so the phone that had them can no longer
// join or command, and the stream to it stops now rather than when it falls silent.
void forgetPhone() {
  phonelink::forget();
  if (!phonelink::shared) return;
  phonelink::Guard g;
  phonelink::shared->session = 0;
  phonelink::shared->heardAt = 0;
}

void phoneTab() {
  settingsShell("Phone", "");
  phonelink::Pairing pairing = phonelink::readPairing();
  PhoneRadioStatus radio = readPhoneRadio();
  phonelink::LinkQuality q = phonelink::quality(frameNow);

  // The code at the left, square; the phone, what to type by hand and the link's state to its right.
  constexpr int split = setX + 16 + phoneCodeSide + 16, codeX = setX + 16, codeY = railTop + 8, right = split + 17;
  vline(split, railTop, H);
  if (!pairing.generation) {
    // No memory for the link at start-up: there is nothing to pair with.
    text(b15, setL, railTop + 60, "The phone link did not start.", dim);
    text(b13, setL, railTop + 82, "Switch the panel off and on.", dim);
  } else {
    if (phoneCode.generation != pairing.generation) {
      char words[qr::capacity + 1];
      phonelink::pairingText(words, sizeof(words));
      phoneCode.generation = qr::encode(words, strlen(words), phoneCode.code) ? pairing.generation : 0;
    }
    if (phoneCode.generation) drawPhoneCode(phoneCode.code, codeX, codeY);
    constexpr int mid = codeX + phoneCodeSide / 2, under = codeY + phoneCodeSide;
    text(b15s, mid, under + 28, "Scan with the True Horizon app", ink, Centre);
    text(b13, mid, under + 50, "The code holds this network, its password", dim, Centre);
    text(b13, mid, under + 68, "and the key that signs the phone's commands.", dim, Centre);
  }

  // The phone, and whether it is connected now.
  const char* state;
  uint16_t colour = dim;
  if (phonelink::pairingStorageError)
    state = "Storage unavailable", colour = amber;
  else if (!phonelink::shared)
    state = "Network did not start", colour = amber;  // No memory for the link: the sketch left the network off.
  else if (q.connected)
    state = "Connected", colour = good;
  else if (radio.up && radio.stations && q.otherVersion)
    state = "The app is another version", colour = amber;  // Its hello was not one this firmware reads.
  else if (radio.up && radio.stations)
    state = "Joined. Open the app.", colour = ice;
  else if (radio.up)
    state = *pairing.phone ? "No phone connected" : "Scan the code to pair";
  else if (radio.failed)
    state = "Network did not start", colour = amber;
  else
    state = "Network starting";
  constexpr int top = railTop;
  iconPhone(right + 8, top + 36, q.connected ? ice : dim);
  if (*pairing.phone)
    textFit(k22, right + 30, top + 34, setR - right - 30, pairing.phone, ink);
  else
    text(k22, right + 30, top + 34, "No phone yet", dim);
  statusDot(right + 34, top + 51, colour);
  text(b13s, right + 44, top + 56, state, colour);
  hline(split + 1, W, top + 72);
  char name[24];
  phonelink::network(name, sizeof(name));
  // For typing by hand, in the figures' face: its digits are evenly spaced, so none reads as a gap.
  auto typed = [&](int y, const char* title, const char* value) {
    text(b13, right, y, title, dim);
    text(k19, setR, y + 1, pairing.generation ? value : DASH DASH, ink, Right);
    rule(right, setR, y + 12);
  };
  typed(top + 102, "Network", name);
  typed(top + 134, "Password", pairing.password);
  // The key that signs commands: 32 hex digits in fours, on two lines. Smaller than the two above,
  // which are all that joining the network needs; the app asks for this one after them.
  text(b13, right, top + 166, "Pairing key", dim);
  for (int line = 0; line < 2; line++) {
    char digits[20] = DASH DASH;
    if (pairing.generation) {
      const uint8_t* s = pairing.secret + line * 8;
      snprintf(digits, sizeof(digits), "%02x%02x %02x%02x %02x%02x %02x%02x", s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]);
    }
    if (pairing.generation || !line) text(k17, setR, top + 166 + line * 19, digits, ink, Right);
  }
  hline(split + 1, W, top + 202);

  // How the link is doing, and the way to end the pairing.
  label(right, top + 228, "LINK");
  int y = top + 258;
  auto row = [&](const char* title, const char* value) {
    dataRow(right, setR, y, title, value);
    y += 32;
  };
  row("Messages a second", q.connected ? fmt("%lu out " DOT " %lu in", (unsigned long)q.flightsPerSecond, (unsigned long)q.pingsPerSecond) : DASH DASH);
  row("Longest gap, last 10 s", q.connected ? fmt("%lu ms", (unsigned long)q.longestGapMs) : DASH DASH);
  row("Commands", q.commands || q.refused ? fmt("%s done " DOT " %s refused", thousands(long(q.commands)), thousands(long(q.refused)))
                                         : "None");
  // Forgetting it takes a second tap; a touch on anything else between forgets the first. It makes a new
  // password and key, so before any phone has joined it is a new code: for one seen by someone it should not be.
  constexpr int keyY = H - 16 - 44, keyW = setR - right;
  bool phone = *pairing.phone;
  key(right, keyY, keyW, 44, confirmForgetPhone ? (phone ? "Confirm forget" : "Confirm new code") : phone ? "Forget phone" : "New code", ForgetPhone, 0,
      confirmForgetPhone ? Danger : pairing.generation ? Plain : Disabled);
}
