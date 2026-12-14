// Typing on the computer's keyboard into the displays' entry fields, as well as spelling with the FMS
// knob (the unit has no keyboard: this stands in for the knob, letter by letter).
//
// Letters, digits and space go to the display the pointer was last on (its screen or bezel), and to
// the other display when that one has no field taking characters. A character a display uses is kept
// from the flight keys (so B, C, T, Z, X spell instead of braking, CWS, trim and rudder while a field
// takes them); one no field takes falls through to them. Enter is ENT, Escape is CLR and Backspace
// steps back a character, on the display last used.
import type { App } from "../app";
import type { GduEvent, KeyId } from "../gdu/events";

export function installTyping(app: App, pfdRoot: HTMLElement, mfdRoot: HTMLElement) {
  let last: "PFD" | "MFD" = "MFD";
  const note = (e: PointerEvent) => {
    const t = e.target as Node | null;
    if (t && pfdRoot.contains(t)) last = "PFD";
    else if (t && mfdRoot.contains(t)) last = "MFD";
  };
  window.addEventListener("pointerdown", note, { capture: true });
  window.addEventListener("pointermove", note, { capture: true, passive: true });

  const key = (k: string): GduEvent => ({ kind: "key", key: k as KeyId });
  const other = (d: "PFD" | "MFD") => (d === "PFD" ? "MFD" : "PFD");
  // The first display (last used, then the other) that uses the event.
  const either = (ev: GduEvent) => app.send(last, ev) || app.send(other(last), ev);

  window.addEventListener(
    "keydown",
    (e) => {
      const tag = (e.target as HTMLElement | null)?.tagName;
      if (tag === "INPUT" || tag === "SELECT" || tag === "TEXTAREA") return;
      if (e.ctrlKey || e.metaKey || e.altKey) return;
      let used = false;
      if (/^Key[A-Z]$/.test(e.code) || /^(Digit|Numpad)[0-9]$/.test(e.code)) {
        // Numpad 7 and 1 are the trim keys only when no field takes them.
        const ch = e.code.slice(-1);
        used = either(key("CHAR_" + ch));
      } else if (e.code === "Space") {
        used = either(key("CHAR_ ")) || either(key("CHAR_SPC"));
      } else if (e.code === "Backspace") {
        used = either(key("CHAR_BKSP"));
        // Never the browser's Back.
        e.preventDefault();
      } else if (e.code === "Enter" || e.code === "NumpadEnter") {
        used = app.send(last, key("ENT"));
      } else if (e.code === "Escape") {
        // The help sheet closes first.
        const help = document.getElementById("help");
        if (help && !help.hidden) return;
        used = app.send(last, key("CLR"));
      }
      if (used) {
        e.preventDefault();
        e.stopImmediatePropagation();
      }
    },
    { capture: true },
  );
}
