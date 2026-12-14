// The Satellite Phone alerts on the other MFD pages (PG p421, p427): the "1 New Text Message" pop-up
// (View / Ignore / Ignore All / SMS), the message view window it opens over the page (Reply / Delete /
// Close), the incoming call pop-up (Answer / Ignore / Phone) with the "Incoming Call" voice, and the
// envelope and ringing phone beside the MFD page title. Pop-ups wait while the airplane is taking off.
import type { App } from "../app";
import type { GduEvent } from "../gdu/events";
import type { Level, Softkey } from "../gdu/softkeys";
import { Ctx, SIZE, rect, roundRect, text } from "../gdu/draw";
import { key } from "./base";
import type { Connext, Sms } from "./connext";
import type { SatPhonePage } from "./phone";
import { drawSmsView } from "./phone";
import { PH, smsSymbol, titleEnvelope, titleRinging } from "./phone-icons";
import { drawCockpitPhone } from "./phone-icons";

export class PhonePopups {
  smsPending: Sms | null = null;
  viewing: Sms | null = null;
  callDismissed = false;
  private lastVoice = 0;
  private voiceCount = 0;
  private liftoffAt = -1e9;
  private wasGround: boolean | null = null;
  constructor(public app: App, public cx: Connext, public page: SatPhonePage) {
    cx.onNewSms.push((m) => {
      if (!cx.popups) return;
      if (this.onPage("sms")) return;
      this.smsPending = m;
    });
    cx.onIncomingCall.push(() => {
      this.callDismissed = false;
      this.voiceCount = 0;
      this.lastVoice = -1e9;
    });
    cx.onCallEnded.push(() => (this.callDismissed = false));
  }
  private onPage(v: "phone" | "sms") {
    return this.app.mfd.current === this.page && this.page.view === v;
  }
  // Taking off: on the runway at speed, or the first minute after lift-off below 1000 ft. [EST]
  inhibited() {
    const s = this.app.sys;
    return (s.sensors.onGround && s.sensors.air.ias > 35) || (!s.sensors.onGround && s.time.sim - this.liftoffAt < 60);
  }
  ringing() {
    const c = this.cx.call;
    return !!c && c.dir === "in" && c.phase === "ringing";
  }
  update() {
    const s = this.app.sys;
    if (this.wasGround === true && !s.sensors.onGround) this.liftoffAt = s.time.sim;
    this.wasGround = s.sensors.onGround;
    // The voice, on the selected cockpit audio, repeating while the phone rings. [EST: every 8 s, 4 times]
    if (this.ringing() && this.cx.callAlerts && !this.inhibited()) {
      const t = performance.now();
      if (this.voiceCount < 4 && t - this.lastVoice > 8000) {
        this.lastVoice = t;
        this.voiceCount++;
        s.audio.say("Incoming Call", 3);
      }
    }
    if (this.smsPending && (this.onPage("sms") || !this.cx.msgs.includes(this.smsPending) || this.smsPending.kind !== "unread")) this.smsPending = null;
    if (this.viewing && !this.cx.msgs.includes(this.viewing)) this.viewing = null;
  }
  callPopup() {
    return this.ringing() && this.cx.callAlerts && !this.callDismissed && !this.onPage("phone") && !this.inhibited();
  }
  smsPopup() {
    return !!this.smsPending && !this.inhibited() && !this.callPopup();
  }
  active() {
    return !!this.viewing || this.callPopup() || this.smsPopup();
  }
  handle(ev: GduEvent): boolean {
    if (this.viewing) {
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH" || ev.key === "ENT")) return (this.viewing = null), true;
      return false;
    }
    return false;
  }
  softkeys(): Level {
    const blank = (): Softkey => ({ label: "", disabled: () => true });
    const row = (ks: Softkey[]): Level => [blank(), blank(), blank(), ...ks, ...Array(9 - ks.length).fill(0).map(blank)];
    if (this.viewing) {
      const m = this.viewing;
      return row([
        key("Reply", () => {
          this.viewing = null;
          this.goSms();
          this.page.newDraft(m.address, "");
        }, { disabled: () => m.kind !== "read" && m.kind !== "unread" }),
        key("Delete", () => {
          this.cx.remove(m);
          this.viewing = null;
        }),
        key("Close", () => (this.viewing = null)),
      ]);
    }
    if (this.callPopup()) {
      return row([
        key("Answer", () => this.cx.answer()),
        key("Ignore", () => (this.callDismissed = true)),
        key("Phone", () => {
          this.callDismissed = true;
          this.goPhone();
        }),
      ]);
    }
    const m = this.smsPending;
    return row([
      key("View", () => {
        if (!m) return;
        this.cx.markRead(m);
        this.viewing = m;
        this.smsPending = null;
      }),
      key("Ignore", () => (this.smsPending = null)),
      key("Ignore All", () => {
        this.smsPending = null;
        this.cx.popups = false;
        this.cx.save();
      }),
      key("SMS", () => {
        this.smsPending = null;
        this.goSms();
      }),
    ]);
  }
  goSms() {
    this.app.mfd.show(this.page);
    this.page.setView("sms");
  }
  goPhone() {
    this.app.mfd.show(this.page);
    this.page.setView("phone");
  }
  draw(ctx: Ctx, now: number) {
    if (this.viewing) return drawSmsView(ctx, this.app, this.viewing);
    // Over softkeys 4-7, just above the softkey bar. [EST position]
    const x = 258, w = 338, h = 168, y = 740 - h;
    roundRect(ctx, x, y, w, h, 6, "#2f3438", "#aab3b9", 2);
    rect(ctx, x + 22, y + 12, w - 44, 64, "#1c2023");
    if (this.callPopup()) {
      drawCockpitPhone(ctx, x + w / 2, y + 32, Math.floor(now / 500) % 2 ? "ringing" : "idle");
      text(ctx, "Incoming Call", x + w / 2, y + 62, PH.white, SIZE.body, "center", 500);
      const lines = ["Iridium", 'Press "Answer" to answer now', 'Press "Ignore" to let it ring', 'Press "Phone" to go to the telephone page'];
      lines.forEach((l, i) => text(ctx, l, x + w / 2, y + 92 + i * 19, i === 0 ? UI_CYAN : PH.white, SIZE.small, "center", 500));
      return;
    }
    smsSymbol(ctx, x + w / 2, y + 32, "unread");
    text(ctx, "1 New Text Message", x + w / 2, y + 62, PH.white, SIZE.body, "center", 500);
    const lines = ['Press "View" to read now', 'Press "Ignore" to read later', 'Press "Ignore All" to ignore & hide future popups', 'Press "SMS" to go to the text messaging page'];
    lines.forEach((l, i) => text(ctx, l, x + w / 2, y + 92 + i * 19, PH.white, SIZE.small, "center", 500));
  }
  // Beside the page title: the ringing phone (incoming call) and the envelope (unread messages).
  drawTitleIcons(ctx: Ctx, x: number, y: number, now: number) {
    let ix = x;
    if (this.ringing()) {
      ctx.save();
      ctx.translate(ix, y);
      ctx.scale(0.62, 0.62);
      titleRinging(ctx, 0, 0, now);
      ctx.restore();
      ix -= 30;
    }
    if (this.cx.unread() > 0) titleEnvelope(ctx, ix, y);
  }
}
const UI_CYAN = "#5ff4f6";
