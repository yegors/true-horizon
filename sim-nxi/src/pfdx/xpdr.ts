// The transponder softkeys on the PFD: Standby / On / ALT, VFR, code entry with the digit keys
// (each digit within 10 s of the last or the entry is cancelled; the new code goes live 5 s after
// the fourth digit), BKSP, and Ident (18 s). The transponder itself (replies, ground mode, the
// ADS-B side) belongs to the cns module, which may take these actions over with sys.ext.xpdrAction.
import type { App } from "../app";

export function installXpdr(app: App) {
  const s = app.sys;
  const r = s.radios;
  const pfd = app.pfd;
  let lastDigitAt = 0;
  let pendingAt = -1;
  const now = () => s.time.sim;
  // Code entry with the PFD's FMS knob (PG 117, Archer PG 154): with the code softkeys showing, the
  // small knob sets the first two digits, the large knob moves to the last two, the small knob sets
  // them, ENT completes. Each pair steps through 00..77 (octal digits). Not mixed with the softkeys.
  let knob: { pair: [number, number]; field: 0 | 1 } | null = null;
  const pairStr = (v: number) => `${v >> 3}${v & 7}`;
  const cancel = () => {
    r.xpdrEntry = null;
    r.xpdrPendingCode = null;
    pendingAt = -1;
    knob = null;
  };
  const prevHandle = pfd.handle.bind(pfd);
  pfd.handle = (ev) => {
    const entering = r.xpdrEntry !== null && r.xpdrPendingCode === null && !pfd.window;
    if (entering && ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      if (!knob) {
        if (r.xpdrEntry !== "") return true; // begun with the softkeys
        const c = String(r.xpdrCode).padStart(4, "0");
        const v = (i: number) => (Number(c[i]) & 7) * 8 + (Number(c[i + 1]) & 7);
        // The first click starts the entry on the first pair, at the present code (the brief's
        // knob convention, as the ADF frequency entry does); the next clicks change it.
        knob = { pair: [v(0), v(2)], field: 0 };
        ev = { kind: "knob", knob: "FMS_INNER", delta: 0 };
      }
      if (ev.knob === "FMS_INNER") knob.pair[knob.field] = (knob.pair[knob.field] + Math.sign(ev.delta) + 64) % 64;
      else knob.field = ev.delta > 0 ? 1 : 0;
      r.xpdrEntry = pairStr(knob.pair[0]) + (knob.field === 1 ? pairStr(knob.pair[1]) : "");
      lastDigitAt = now();
      return true;
    }
    if (knob && ev.kind === "key" && ev.key === "ENT" && r.xpdrEntry !== null) {
      // ENT completes the entry: the code as shown (the last pair as it stood if never reached). [EST: live at once]
      r.xpdrCode = Number(pairStr(knob.pair[0]) + pairStr(knob.pair[1]));
      cancel();
      pfd.softkeys.home();
      return true;
    }
    if (knob && ev.kind === "key" && ev.key === "CLR") {
      cancel();
      pfd.softkeys.home();
      return true;
    }
    return prevHandle(ev);
  };
  pfd.xpdrAction = (a: string) => {
    const ext = s.ext.xpdrAction as ((a: string) => boolean) | undefined;
    if (ext && ext(a)) return true;
    if (a.startsWith("MODE_")) {
      r.xpdrMode = a.slice(5) as any;
      return true;
    }
    switch (a) {
      case "VFR":
        if (r.xpdrCode !== r.vfrCode) {
          r.codeBeforeVfr = r.xpdrCode;
          r.xpdrCode = r.vfrCode;
        } else if (r.codeBeforeVfr !== null) r.xpdrCode = r.codeBeforeVfr;
        cancel();
        return true;
      case "CODE":
        knob = null;
        r.xpdrEntry = "";
        r.xpdrPendingCode = null;
        pendingAt = -1;
        lastDigitAt = now();
        return true;
      case "BKSP":
        if (r.xpdrEntry) {
          r.xpdrEntry = r.xpdrEntry.slice(0, -1);
          r.xpdrPendingCode = null;
          pendingAt = -1;
          lastDigitAt = now();
        }
        return true;
      case "CANCEL":
        cancel();
        return true;
      case "IDENT":
        if (r.xpdrPendingCode !== null) {
          r.xpdrCode = r.xpdrPendingCode;
          cancel();
        } else if (r.xpdrEntry !== null) cancel();
        if (r.xpdrMode !== "STBY" && r.xpdrMode !== "OFF") r.identUntil = performance.now() + 18000;
        return true;
    }
    if (a.startsWith("DIGIT_")) {
      if (knob) return true; // an entry begun with the FMS knob is finished with it (PG 117)
      if (r.xpdrEntry === null || r.xpdrEntry.length >= 4) r.xpdrEntry = "";
      r.xpdrEntry += a.slice(6);
      lastDigitAt = now();
      if (r.xpdrEntry.length === 4) {
        r.xpdrPendingCode = Number(r.xpdrEntry);
        pendingAt = now();
      }
      return true;
    }
    return false;
  };
  app.afterStep.push(() => {
    const t = now();
    if (r.xpdrPendingCode !== null && pendingAt >= 0 && t - pendingAt >= 5) {
      r.xpdrCode = r.xpdrPendingCode;
      cancel();
      pfd.softkeys.home();
    } else if (r.xpdrEntry !== null && r.xpdrPendingCode === null && t - lastDigitAt > 10) {
      // Too slow: the entry is dropped and the old code stays.
      cancel();
      pfd.softkeys.home();
    }
  });
}
