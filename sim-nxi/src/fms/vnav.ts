// Vertical navigation: the designated altitudes of the plan (database ones in arrivals and approaches
// before the FAF, and the pilot's), the descent path back from the active vertical waypoint at the
// flight path angle, top and bottom of descent, the required vertical speed, the vertical deviation,
// the "TOD within 1 minute" annunciation with its "Vertical track" voice, and the VNV messages.
import type { VnavGuidance } from "../sys/contracts";
import { DEG, clamp, norm180 } from "../nav/geo";
import type { Fms } from "./fms";
import { FplLeg, HEADING_LEGS, HOLD_LEGS, isLocApproach, isRnav } from "./plan";

const SUPPORTED = new Set(["AF", "CD", "CF", "CI", "CR", "DF", "FC", "FD", "PI", "RF", "TF", "IF"]);
const MSG = {
  unable: "UNABLE V WPT – Can’t reach current vertical waypoint.",
  xtk: "VNV UNAVAILABLE. – Excessive crosstrack error.",
  tke: "VNV UNAVAILABLE. – Excessive track angle error.",
  leg: "VNV UNAVAILABLE. – Unsupported leg type in flight plan.",
  ptk: "VNV UNAVAILABLE. – Parallel course selected.",
};

export class Vnav {
  enabled = true;
  fpa = 3.0; // degrees, the descent angle (shown negative)
  guidance: VnavGuidance | null = null;
  wpt: FplLeg | null = null;
  targetAlt: number | null = null;
  todSec: number | null = null;
  bodSec: number | null = null;
  vsReq: number | null = null;
  vdev: number | null = null;
  // Vertical direct-to: a path from present position straight to the waypoint's altitude.
  vdto: { leg: FplLeg; grad: number } | null = null;
  predicted = new Map<FplLeg, number>();
  invalid = new Set<FplLeg>();
  private voiced = new Set<number>();
  private unableFor = new Set<number>();
  private tkeSince = -1; // (afcs) sim time the track angle error went beyond 75 degrees
  private floorGrad = new Map<number, number>(); // (afcs) steeper paths that keep above an earlier constraint

  constructor(private fms: Fms) {}

  onLegChange() {
    /* the active vertical waypoint is found again each frame */
  }
  vsTarget(): number | null {
    const gs = this.fms.sys.sensors.gps.gs;
    if (gs < 30) return null;
    return -(gs * 6076.115) / 60 * Math.tan(this.fpa * DEG);
  }
  setVsTarget(fpm: number) {
    const gs = Math.max(30, this.fms.sys.sensors.gps.gs);
    this.fpa = clamp(Math.atan(-fpm / ((gs * 6076.115) / 60)) / DEG, 0.1, 6.0);
  }

  // The altitude a leg is flown to, when designated.
  designatedAlt(l: FplLeg): number | null {
    if (l.userAlt !== null) return l.userAlt;
    if (l.designated && l.dbAlt && !l.altRemoved) return this.fms.compensated(l, l.dbAlt.ft) ?? l.dbAlt.ft;
    return null;
  }
  // The FAF of a vertically guided approach and anything after it cannot carry a VNV altitude.
  private pastVerticalFaf(l: FplLeg): boolean {
    const b = this.fms.fpl.approach;
    if (!b || !b.legs.includes(l)) return false;
    const fi = b.legs.findIndex((x) => x.roles.includes("FAF"));
    if (fi < 0) return false;
    const i = b.legs.indexOf(l);
    const a = b.approach;
    const vertical = a && (isLocApproach(a) || (isRnav(a) && (a.service?.LPV || a.service?.["LNAV/VNAV"] || a.service?.LP)));
    return i > fi || (i === fi && !!vertical) || l.seg === "missed";
  }

  altView(l: FplLeg): any {
    const inv = this.invalid.has(l);
    if (l.userAlt !== null) return { kind: "AT", ft: l.userAlt, designated: true, pilot: true, invalid: inv };
    if (l.dbAlt && !l.altRemoved) {
      // Temperature compensated: the corrected value, slanted with a snowflake.
      const c = this.fms.compensated(l, l.dbAlt.ft);
      return { kind: l.dbAlt.kind, ft: c ?? l.dbAlt.ft, ft2: l.dbAlt.ft2, designated: l.designated, pilot: false, invalid: inv && l.designated, tempComp: c !== null };
    }
    const p = this.predicted.get(l);
    if (p !== undefined) return { kind: "AT", ft: p, designated: false, pilot: false, predicted: true };
    return null;
  }

  update(_dt: number) {
    const f = this.fms;
    const s = f.sys;
    const g = f.guidance;
    this.predicted.clear();
    this.invalid.clear();
    this.guidance = null;
    this.wpt = null;
    this.targetAlt = this.todSec = this.bodSec = this.vsReq = this.vdev = null;
    if (!f.active || !g.active) return;
    const alt = s.sensors.air.alt;
    const gs = Math.max(s.sensors.gps.gs, 30);
    const legs = f.legs;
    const offRoute = f.dto && !f.dto.inPlan;
    const ai = offRoute ? -1 : legs.indexOf(f.active);
    const list = offRoute ? [f.active] : legs.slice(ai);
    // Along-plan distances from the aircraft to each leg's end.
    const dist: number[] = [];
    let d = g.dis;
    list.forEach((l, k) => {
      if (k > 0) d += l.legDist ?? 0;
      dist.push(d);
    });
    // Flag invalid designations: climbs, past a vertically guided FAF.
    for (const l of list) {
      const a = this.designatedAlt(l);
      if (a === null) continue;
      if (this.pastVerticalFaf(l) && l.userAlt !== null) this.invalid.add(l);
    }
    if (!this.enabled || f.obs || f.susp || s.sensors.gps.dr) {
      s.alerts.clear("vnv-unavail");
      return;
    }
    // No vertical guidance on a parallel track: said once a vertical waypoint lies ahead.
    if (f.ptk) {
      if (list.some((l) => this.designatedAlt(l) !== null && this.designatedAlt(l)! < alt - 75)) s.alerts.post("vnv-unavail", MSG.ptk, "message");
      else s.alerts.clear("vnv-unavail");
      return;
    }
    // The active vertical waypoint.
    let k = -1;
    for (let i = 0; i < list.length; i++) {
      const l = list[i];
      if (l.seg === "missed") break;
      const a = this.designatedAlt(l);
      if (a === null || this.invalid.has(l) || this.unableFor.has(l.uid)) continue;
      if (this.pastVerticalFaf(l)) continue;
      if (a > alt + 250) {
        this.invalid.add(l); // would need a climb
        continue;
      }
      if (Math.abs(a - alt) < 75 && i === 0 && !this.vdto) continue;
      if (a >= alt - 75) continue; // at or below it already: nothing to descend for
      k = i;
      break;
    }
    if (k < 0) {
      s.alerts.clear("vnv-unavail");
      return;
    }
    const w = list[k];
    const target = this.designatedAlt(w)!;
    const offset = f.dto && f.dto.leg === w ? f.dto.vnvOffset : 0;
    const dW = Math.max(0.01, dist[k] - offset);
    let grad = this.vdto && this.vdto.leg === w ? this.vdto.grad : Math.tan(this.fpa * DEG) * 6076.115; // ft per NM
    // (afcs) An altitude designated at a waypoint still ahead of this one (an AT or AT-OR-ABOVE the
    // aircraft has descended to) is a floor: the path to this waypoint must not pass under it. When
    // the angle would, the descent starts at that waypoint, steeper (up to 6 degrees). [EST]
    const floorGrad = this.floorGrad.get(w.uid);
    if (floorGrad !== undefined && !(this.vdto && this.vdto.leg === w)) grad = Math.max(grad, floorGrad);
    for (let i = 0; i < k && !(this.vdto && this.vdto.leg === w); i++) {
      const a = this.designatedAlt(list[i]);
      const run = dW - dist[i];
      if (a === null || a <= target || a > alt + 75 || run < 0.1 || this.invalid.has(list[i])) continue;
      if (target + run * grad < a - 1) {
        const g2 = (a - target) / run;
        if (Math.atan(g2 / 6076.115) / DEG <= 6) {
          grad = g2;
          this.floorGrad.set(w.uid, g2);
        }
      }
    }
    const todDist = (alt - target) / grad;
    const before = dW > todDist;
    const pathAlt = target + dW * grad;
    // Unavailable (unsupported legs ahead, cross-track or track angle beyond limits): reported once
    // the descent is near (a minute before TOD) or under way. [EST] 10 NM, 75 degrees.
    const soon = !before || ((dW - todDist) / gs) * 3600 <= 60;
    let why: string | null = null;
    for (let i = 0; i <= k; i++) {
      const l = list[i];
      if (!SUPPORTED.has(l.pt) && !(i === 0 && l.pt === "DF")) why = MSG.leg;
    }
    if (Math.abs(g.xtk) > 10) why = why ?? MSG.xtk;
    const tke = Math.abs(norm180(s.sensors.gps.trackMag - g.dtk));
    // (afcs) Only a lasting track angle error: the turn onto the next leg at a fly-by waypoint (a
    // course reversal at an IAF) passes through it without losing the path. [EST 45 s]
    const tkeNow = tke > 75 && !HEADING_LEGS.has(f.active.pt) && s.sensors.gps.gs > 30;
    const t = f.sys.sim.get("Time");
    if (!tkeNow) this.tkeSince = -1;
    else if (this.tkeSince < 0) this.tkeSince = t;
    if (tkeNow && t - this.tkeSince > 45) why = why ?? MSG.tke;
    if (why && soon) {
      s.alerts.post("vnv-unavail", why, "message");
      return;
    }
    s.alerts.clear("vnv-unavail");
    // Can't make it: more than 6 degrees needed from here.
    const needed = Math.atan((alt - target) / (dW * 6076.115)) / DEG;
    if (!before && needed > 6 && alt - pathAlt > 500) {
      if (!this.unableFor.has(w.uid)) s.alerts.post("vnv-unable", MSG.unable, "message");
      this.unableFor.add(w.uid);
      return;
    }
    this.wpt = w;
    this.targetAlt = target;
    this.todSec = before ? ((dW - todDist) / gs) * 3600 : 0;
    this.bodSec = (dW / gs) * 3600;
    this.vsReq = -(alt - target) / ((dW / gs) * 60);
    this.vdev = before ? 0 : alt - pathAlt;
    // Predicted altitudes on the waypoints before it.
    for (let i = 0; i < k; i++) {
      const l = list[i];
      if (this.designatedAlt(l) !== null || l.dbAlt) continue;
      const pa = target + Math.max(0, dW - (dist[i] - 0)) * grad;
      if (pa < alt - 100) this.predicted.set(l, Math.round(pa / 100) * 100);
    }
    // Far below the target: nothing to show. [250 ft]
    if (alt < target - 250) return;
    // TOD within a minute: the voice, once.
    if (this.todSec > 0 && this.todSec <= 60 && !this.voiced.has(w.uid)) {
      this.voiced.add(w.uid);
      s.audio.say("Vertical track");
    }
    const displayed = (this.todSec > 0 && this.todSec <= 60) || !before;
    this.guidance = {
      targetAlt: target,
      vdevFt: this.vdev,
      requiredVs: this.vsReq,
      fpa: (this.vdto && this.vdto.leg === w) || this.floorGrad.has(w.uid) ? Math.atan(grad / 6076.115) / DEG : this.fpa,
      pathActive: !before,
      todInSeconds: before ? this.todSec : null,
      bodInSeconds: !before ? this.bodSec : null,
      armed: true,
    };
    (this.guidance as any).displayed = displayed;
  }

  // Vertical direct-to the leg's designated altitude, from present position.
  verticalDirectTo(l: FplLeg) {
    const f = this.fms;
    const a = this.designatedAlt(l);
    if (a === null) return;
    const alt = f.sys.sensors.air.alt;
    const legs = f.legs;
    const ai = f.active ? legs.indexOf(f.active) : -1;
    const k = legs.indexOf(l);
    if (ai < 0 || k < ai) return;
    let d = f.guidance.dis;
    for (let i = ai + 1; i <= k; i++) d += legs[i].legDist ?? 0;
    if (d <= 0.1 || alt <= a) return;
    this.vdto = { leg: l, grad: (alt - a) / d };
    this.enabled = true;
  }

  stateSummary() {
    return {
      enabled: this.enabled,
      wpt: this.wpt?.ident ?? null,
      target: this.targetAlt,
      todSec: this.todSec !== null ? Math.round(this.todSec) : null,
      vdev: this.vdev !== null ? Math.round(this.vdev) : null,
      vsReq: this.vsReq !== null ? Math.round(this.vsReq) : null,
      displayed: (this.guidance as any)?.displayed ?? false,
    };
  }
}
