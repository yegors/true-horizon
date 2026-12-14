// A waypoint field of an MFD page that works like the flight plan's (PG p34, p156-157): the first click
// of the small knob opens the Waypoint Information window, clockwise spelling the identifier (the
// database completes it), anticlockwise showing the waypoint lists (FPL / NRST / RECENT / USER: the small
// knob changes the list, the large knob picks from it); ENT accepts, CLR cancels.
import type { Field } from "./fields";
import type { GduEvent } from "../gdu/events";
import { WptEntry } from "../fms/entry";

export function waypointField(id: string, entry: WptEntry, opts: { current: () => string; enabled?: () => boolean }): Field {
  const knob = (k: "FMS_INNER" | "FMS_OUTER", d: number): GduEvent => ({ kind: "knob", knob: k, delta: d });
  return {
    id,
    enabled: opts.enabled,
    editing: () => entry.busy,
    cancel: () => {
      entry.edit.cancel();
      entry.sub = null;
      entry.dupes = null;
    },
    inner(d) {
      if (!entry.busy) {
        if (d < 0) entry.submenu();
        else entry.spell(opts.current());
        return true;
      }
      entry.handle(knob("FMS_INNER", d));
      return true;
    },
    outer(d) {
      if (!entry.busy) return false;
      entry.handle(knob("FMS_OUTER", d));
      return true;
    },
    // ENT accepts: the cursor moves on once a waypoint is chosen (it stays while a list is still open).
    ent() {
      if (!entry.busy) return false;
      entry.handle({ kind: "key", key: "ENT" });
      return entry.busy;
    },
    clr() {
      if (!entry.busy) return false;
      entry.handle({ kind: "key", key: "CLR" });
      entry.sub = null;
      entry.dupes = null;
      return true;
    },
    char(c) {
      if (!entry.busy) entry.spell("");
      return entry.handle({ kind: "key", key: ("CHAR_" + c) as any });
    },
  };
}
