// The database update from the SD card in the MFD's bottom slot (PG p459-461). With the card in at
// power-up (or put in while powered) the MFD copies the card's databases into its standby set, then
// synchronizes them to the PFD; the Aux - Databases page shows the progress and "Sync Complete", and
// the standby databases newer than the active ones are marked (cyan arrows) to become active at the
// next power cycle. Until the sync is done the units' standby databases differ: "DB MISMATCH –
// Standby Navigation database mismatch." The card's contents are the next cycle of each dated
// database (the navigation data itself stays the FAA CIFP the simulator flies with); the times are
// our own [EST].
import type { App } from "../app";
import type { Sys } from "../sys/contracts";
import { DbInfo, databases } from "./aux-pages";
import { dbCardInserted } from "../fms/sdcard";

const COPY_S = 45; // [EST] card to the MFD's standby
const SYNC_S = 30; // [EST] MFD to PFD
const DAY = 86400e3;

type Rec = Pick<DbInfo, "cycle" | "effective" | "expires">;
export type DbUpdatePhase = "idle" | "copy" | "sync" | "done";

// The next cycle's name: "2613" -> "2701" (13 cycles a year), "26B6" -> "26B7" (7 [EST]).
function nextCycle(c: string, period: number): string {
  const yy = Number(c.slice(0, 2));
  const pad = (n: number) => String(n).padStart(2, "0");
  if (/^\d{4}$/.test(c)) {
    const n = Number(c.slice(2));
    return n >= 13 ? `${pad(yy + 1)}01` : `${pad(yy)}${pad(n + 1)}`;
  }
  const m = /^(\d\d)([A-Z])(\d+)$/.exec(c);
  if (!m) return c;
  const n = Number(m[3]);
  const max = period >= 56 ? 7 : 13;
  return n >= max ? `${pad(yy + 1)}${m[2]}1` : `${m[1]}${m[2]}${n + 1}`;
}
const PERIOD: Record<string, number> = { Navigation: 28, Obstacle: 56, SafeTaxi: 56, "Airport Directory": 56, FliteCharts: 28, "IFR/VFR Charts": 28 };

export class DbUpdate {
  phase: DbUpdatePhase = "idle";
  t = 0; // seconds into the phase
  private card: Map<string, Rec> | null = null; // what the card holds
  private over: Record<string, Partial<DbInfo>> = {};
  constructor(public app: App, public activate: Set<string>) {
    app.sys.ext.dbOverrides = this.over;
  }
  get sys(): Sys {
    return this.app.sys;
  }
  // The card's databases: the cycle after the one the system first had.
  private cardContents(): Map<string, Rec> {
    if (this.card) return this.card;
    const m = new Map<string, Rec>();
    for (const d of databases(this.sys)) {
      const p = PERIOD[d.name];
      if (p && d.expires) m.set(d.name, { cycle: nextCycle(d.cycle, p), effective: d.expires, expires: new Date(d.expires.getTime() + p * DAY) });
    }
    return (this.card = m);
  }
  // Databases on the card that are neither active nor in standby yet.
  private newOnCard(): string[] {
    const card = this.cardContents();
    return databases(this.sys).filter((d) => {
      const c = card.get(d.name);
      return c && c.cycle !== d.cycle && c.cycle !== d.standbyCycle;
    }).map((d) => d.name);
  }
  // The MFD has booted with the card in, or the card went in while it runs.
  start() {
    if (this.phase === "copy" || this.phase === "sync") return;
    if (!dbCardInserted() || !this.newOnCard().length) return;
    this.phase = "copy";
    this.t = 0;
  }
  // The card came out (or the power went) before the end: the copy stops; it starts again with the
  // card in at the next power-up. [EST]
  abort(cardRemoved: boolean) {
    if (this.phase !== "copy" && this.phase !== "sync") return;
    this.phase = "idle";
    this.sys.ext.dbMismatch = { ...(this.sys.ext.dbMismatch ?? {}), standby: false };
    if (cardRemoved) this.sys.alerts.post("db-card2-rem", "MFD1 CARD 2 REM – Card 2 was removed.  Reinsert card.", "message");
  }
  update(dt: number) {
    const s = this.sys;
    if (this.phase === "copy" || this.phase === "sync") {
      s.ext.dbMismatch = { ...(s.ext.dbMismatch ?? {}), standby: true };
      this.t += dt;
      if (this.phase === "copy" && this.t >= COPY_S) {
        // The MFD's standby set now holds the card's databases.
        const card = this.cardContents();
        for (const name of this.newOnCard()) {
          const c = card.get(name)!;
          this.over[name] = { ...(this.over[name] ?? {}), standbyCycle: c.cycle, standbyEffective: c.effective };
        }
        this.phase = "sync";
        this.t = 0;
      } else if (this.phase === "sync" && this.t >= SYNC_S) {
        this.phase = "done";
        this.t = 0;
        s.ext.dbMismatch = { ...(s.ext.dbMismatch ?? {}), standby: false };
        // The new standby databases are set to become active at the next power cycle.
        for (const d of databases(s)) if (this.card?.get(d.name)?.cycle === d.standbyCycle) this.activate.add(d.name);
      }
    }
  }
  // Power cycle: the marked standby databases become active, the old active ones standby.
  powerUp(marked: string[]) {
    for (const d of databases(this.sys)) {
      if (!marked.includes(d.name) || !d.standbyCycle || d.standbyCycle === d.cycle) continue;
      const per = PERIOD[d.name] ?? 28;
      const eff = d.standbyEffective ?? null;
      this.over[d.name] = {
        ...(this.over[d.name] ?? {}),
        cycle: d.standbyCycle,
        effective: eff,
        expires: eff ? new Date(eff.getTime() + per * DAY) : d.expires,
        standbyCycle: d.cycle,
        standbyEffective: d.effective,
      };
    }
    this.activate.clear();
    if (this.phase === "done") this.phase = "idle";
  }
  // The Status box's lines while an update runs. [EST] wording of the in-progress texts.
  status(): { update: string | null; sync: string | null } {
    const pct = (t: number, of: number) => `${Math.min(99, Math.floor((100 * t) / of))}%`;
    switch (this.phase) {
      case "copy": return { update: "Loading databases from card to standby", sync: `Copying to MFD1  ${pct(this.t, COPY_S)}` };
      case "sync": return { update: "Loading databases from card to standby", sync: `Syncing PFD1  ${pct(this.t, SYNC_S)}` };
      case "done": return { update: null, sync: "Sync Complete" };
      default: return { update: null, sync: null };
    }
  }
  reset() {
    this.phase = "idle";
    this.t = 0;
    this.activate.clear();
    for (const k of Object.keys(this.over)) delete this.over[k];
    this.card = null;
    this.sys.ext.dbMismatch = { ...(this.sys.ext.dbMismatch ?? {}), standby: false };
  }
}
