// Aux - Satellite Phone (GSR 56, Iridium): one page in the Aux group with two views, Aux - Telephone
// (Phone softkey) and Aux - Text Messaging (SMS softkey). PG §8.6.
//
// Telephone: the Phone Status box (aircraft outline, the cockpit phone and the Iridium phone with their
// states and the line between them), Volume Out, Contact Details and the Contacts list (up to 250).
// Dial opens the Phone Call window (number from the keypad softkeys), Answer / Hold / Hangup work the
// call, Keypad sends tones. Text Messaging: the SMS Text Messages list (inbox, outbox, drafts, any
// combination, sorted by date/time, type or address), the Notices box, the draft, view and
// predefined-message windows, and composing with the FMS knobs and the Numbers / Symbols / Caps Lock
// softkeys.
//
// Away from the page: the "1 New Text Message" pop-up and the incoming call pop-up, the message view
// window over any page, and the envelope / ringing phone beside the MFD page title.
import type { App } from "../app";
import type { MfdPage } from "../mfd/mfd";
import type { GduEvent } from "../gdu/events";
import type { Level, Softkey } from "../gdu/softkeys";
import { Menu } from "../gdu/menu";
import { Ctx, SIZE, line, measure, rect, roundRect, text } from "../gdu/draw";
import { Confirm, key } from "./base";
import { UI, box, button, pageBackground, scrollFirst, scrollbar } from "./ui";
import { Connext, Contact, MAX_CONTACTS, MAX_MESSAGES, SMS_MAX, Sms } from "./connext";
import { TextEntry, wrapPlain } from "./textentry";
import { PH, connectionLine, drawCockpitPhone, drawIridiumPhone, phoneStateText, signalBars, smsSymbol } from "./phone-icons";
import { pad } from "../nav/geo";

const MONTHS = ["JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"];
const SYMBOLS = [".", ",", "?", "!", "@", "-", "'", "/", ":", "&", "#"];
const PREVIEW = "#7fb7bc"; // the second line of a list row (message text)

type Focus = "to" | "msg" | "title";
// The SMS Text Message Draft and Predefined SMS Text Message windows: each field's accepted text, and
// the entry that spells the field under the cursor (its chars are null while the field is only
// highlighted).
interface Draft {
  kind: "sms" | "pre";
  existing?: Sms;
  focus: Focus;
  vals: Record<Focus, string>;
  ents: Record<Focus, TextEntry>;
}

// Time stamps as the list prints them: "01-APR-17" and "04:39" + "PM" (per the system time format).
export function smsDate(app: App, ms: number): string {
  const off = app.sys.settings.sys.dateTimeFormat === "UTC" ? 0 : app.sys.settings.sys.timeOffsetMin;
  const d = new Date(ms + off * 60000);
  return `${pad(d.getUTCDate(), 2)}-${MONTHS[d.getUTCMonth()]}-${pad(d.getUTCFullYear() % 100, 2)}`;
}
export function smsTime(app: App, ms: number): [string, string] {
  const f = app.sys.settings.sys.dateTimeFormat;
  const off = f === "UTC" ? 0 : app.sys.settings.sys.timeOffsetMin;
  const d = new Date(ms + off * 60000);
  const h = d.getUTCHours();
  if (f === "LOCAL 12hr") return [`${pad(h % 12 || 12, 2)}:${pad(d.getUTCMinutes(), 2)}`, h >= 12 ? "PM" : "AM"];
  return [`${pad(h, 2)}:${pad(d.getUTCMinutes(), 2)}`, f === "UTC" ? "UTC" : "LCL"];
}

// A floating window with a title (Phone Call, SMS Text Message Draft...).
function windowFrame(ctx: Ctx, x: number, y: number, w: number, h: number, title: string) {
  roundRect(ctx, x, y, w, h, 6, "#2c3135", "#b9c2c8", 2);
  text(ctx, title, x + w / 2, y + 16, UI.value, SIZE.small, "center", 500);
}
function innerBox(ctx: Ctx, x: number, y: number, w: number, h: number, title?: string) {
  box(ctx, x, y, w, h, title, "#1f2326");
}

export class SatPhonePage implements MfdPage {
  group = "Aux" as const;
  name = "Satellite Phone";
  view: "phone" | "sms" = "phone";
  // Telephone.
  cursor = false;
  ctSel = 0;
  ctFirst = 0;
  edit: { contact: Contact | null; field: number; vals: string[]; ents: TextEntry[] } | null = null;
  dial: { focus: "net" | "num" | "ok" | "cancel"; num: TextEntry } | null = null;
  keypad = false;
  confirm: Confirm | null = null;
  // Text messaging.
  msgSel = 0;
  msgFirst = 0;
  show = { in: true, out: false, draft: false };
  sort: "time" | "type" | "address" = "time";
  predefMode = false;
  draft: Draft | null = null;
  viewing: Sms | null = null;
  picker: { index: number } | null = null;
  entryLevel: "num" | "sym" | null = null;
  arrange = false;

  constructor(public app: App, public cx: Connext) {}
  get sys() {
    return this.app.sys;
  }
  title() {
    return this.view === "phone" ? "Aux – Telephone" : "Aux – Text Messaging";
  }
  cursorActive() {
    return this.cursor || !!this.edit || !!this.dial || this.keypad || !!this.confirm || !!this.draft || !!this.viewing;
  }
  enter() {}
  leave() {
    this.cursor = false;
    this.edit = null;
    this.dial = null;
    this.keypad = false;
    this.confirm = null;
    this.picker = null;
    this.entryLevel = null;
    this.arrange = false;
    this.viewing = null;
    // A draft in progress is kept as a draft.
    const d = this.draft;
    if (d && d.kind === "sms" && (this.dv(d, "msg") || this.dv(d, "to"))) this.cx.saveDraft(this.dv(d, "to"), this.dv(d, "msg"), d.existing);
    this.draft = null;
  }
  setView(v: "phone" | "sms") {
    if (this.view === v) return;
    const d = this.draft;
    this.leave();
    void d;
    this.view = v;
    this.app.mfd.softkeys.home();
  }
  // Frame softkeys (Engine, Checklist) are absent while a window with its own keys is open.
  noFrameKeys() {
    return !!this.draft || !!this.viewing || !!this.dial || this.keypad || this.entryLevel !== null;
  }

  // ================================================================================================
  // Telephone
  // ================================================================================================
  contactRows(): (Contact | null)[] {
    return [...this.cx.contacts, null]; // null = "New Entry"
  }
  selectedContact(): Contact | null {
    if (!this.cursor || this.edit) return null;
    return this.contactRows()[this.ctSel] ?? null;
  }
  // Contact Details: the cursor goes to the Name field, highlighted whole (PG p420 Fig 8-25); the
  // small knob starts spelling, ENT accepts a field and moves to the next one, then Save.
  startEdit(c: Contact | null) {
    if (!c && this.cx.contacts.length >= MAX_CONTACTS) return;
    this.edit = { contact: c, field: 0, vals: [c?.name ?? "", c?.phone ?? "", c?.email ?? ""], ents: [new TextEntry(20, "upper"), new TextEntry(20, "digits"), new TextEntry(40, "text")] };
  }
  private editEntry(): TextEntry | null {
    const e = this.edit;
    if (!e) return null;
    return e.ents[e.field] ?? null;
  }
  // The field's text: what is being spelled, else what was accepted.
  private editValue(i: number): string {
    const e = this.edit!;
    const t = e.ents[i];
    return t?.editing ? t.value() : (e.vals[i] ?? "");
  }
  // Moves the cursor to another field (0-2 the fields, 3 Save, 4 Cancel); a field being spelled keeps
  // what was spelled.
  private editMove(to: number) {
    const e = this.edit!;
    const cur = this.editEntry();
    if (cur?.editing) e.vals[e.field] = cur.stop();
    e.field = Math.max(0, Math.min(4, to));
  }
  saveEdit() {
    const e = this.edit!;
    const c: Contact = { name: this.editValue(0).trim() || "CONTACT", phone: this.editValue(1), email: this.editValue(2) };
    if (e.contact) Object.assign(e.contact, c);
    else {
      this.cx.contacts.push(c);
      this.ctSel = this.cx.contacts.length - 1;
    }
    this.cx.save();
    this.edit = null;
  }
  openDial(number = "") {
    if (!this.cx.canCall()) return;
    const num = new TextEntry(20, "digits");
    num.chars = [...number];
    num.pos = number.length;
    this.dial = { focus: number ? "ok" : "net", num };
    if (!number) num.chars = null;
  }
  callContact(c: Contact | null) {
    if (c?.phone && this.cx.dial(c.phone)) this.cursor = false;
  }
  deleteContact(c: Contact) {
    this.confirm = new Confirm("Delete Contact", `Delete ${c.name}?`, ["OK", "Cancel"], (i) => {
      this.confirm = null;
      if (i !== 0) return;
      this.cx.contacts = this.cx.contacts.filter((x) => x !== c);
      this.cx.save();
      this.ctSel = Math.min(this.ctSel, this.cx.contacts.length);
    }, 640, 330, 340);
  }

  // ================================================================================================
  // Text messaging
  // ================================================================================================
  list(): Sms[] {
    if (this.predefMode) return this.cx.predefined().sort((a, b) => b.time - a.time);
    const ms = this.cx.stored().filter((m) => {
      if (m.kind === "unread" || m.kind === "read") return this.show.in;
      if (m.kind === "draft") return this.show.draft;
      return this.show.out;
    });
    const rank: Record<string, number> = { unread: 0, read: 1, sending: 2, failed: 3, sent: 4, draft: 5 };
    if (this.sort === "type") ms.sort((a, b) => rank[a.kind] - rank[b.kind] || b.time - a.time);
    else if (this.sort === "address") ms.sort((a, b) => a.address.toLowerCase().localeCompare(b.address.toLowerCase()) || b.time - a.time);
    else ms.sort((a, b) => b.time - a.time);
    return ms;
  }
  viewingLabel() {
    if (this.predefMode) return "Predefined Messages";
    const { in: i, out: o, draft: d } = this.show;
    if (i && o && d) return "All Messages";
    const parts = [i && "Inbox", o && "Outbox", d && "Drafts"].filter(Boolean) as string[];
    return parts.length ? parts.join(" & ") : "None";
  }
  selectedMsg(): Sms | null {
    if (!this.cursor) return null;
    return this.list()[this.msgSel] ?? null;
  }
  private makeDraft(kind: "sms" | "pre", focus: Focus, vals: Record<Focus, string>, existing?: Sms) {
    this.draft = { kind, existing, focus, vals, ents: { to: new TextEntry(SMS_MAX, "text"), msg: new TextEntry(SMS_MAX, "text"), title: new TextEntry(20, "upper") } };
    this.viewing = null;
    this.cursor = false;
    this.picker = null;
    this.entryLevel = null;
  }
  // The SMS Text Message Draft window: the cursor on To (highlighted), or on Message when the address
  // is already there (a reply, a contact's e-mail) (PG p429-430, Fig 8-35).
  newDraft(to = "", text = "", existing?: Sms) {
    this.makeDraft("sms", to ? "msg" : "to", { to, msg: text, title: "" }, existing);
  }
  // The Predefined SMS Text Message window: the cursor on Title (PG p430-431, Fig 8-37).
  newPredefined(existing?: Sms) {
    this.makeDraft("pre", "title", { to: "", msg: existing?.text ?? "", title: existing?.title ?? "" }, existing);
  }
  private entry(d: Draft): TextEntry {
    return d.ents[d.focus];
  }
  // A field's text: what is being spelled, else what was accepted.
  dv(d: Draft, f: Focus): string {
    const t = d.ents[f];
    return t.editing ? t.value() : d.vals[f];
  }
  // Ends the spelling of the field under the cursor, keeping what was spelled.
  private accept(d: Draft) {
    const t = this.entry(d);
    if (t.editing) d.vals[d.focus] = t.stop();
  }
  private draftFields(d: Draft): Focus[] {
    return d.kind === "sms" ? ["to", "msg"] : ["title", "msg"];
  }
  sendDraft() {
    const d = this.draft;
    if (!d || d.kind !== "sms") return;
    const to = this.dv(d, "to"), msg = this.dv(d, "msg");
    if (!to || !msg) return;
    this.cx.send(to, msg, d.existing);
    this.draft = null;
    this.entryLevel = null;
  }
  saveDraft() {
    const d = this.draft;
    if (!d) return;
    const to = this.dv(d, "to"), msg = this.dv(d, "msg"), title = this.dv(d, "title");
    if (d.kind === "sms") this.cx.saveDraft(to, msg, d.existing);
    else if (title || msg) this.cx.savePredefined(title || "UNTITLED", msg, d.existing);
    this.draft = null;
    this.entryLevel = null;
  }
  cancelDraft() {
    this.draft = null;
    this.entryLevel = null;
    this.picker = null;
  }
  deleteDraft() {
    const d = this.draft;
    if (d?.existing) this.cx.remove(d.existing);
    this.cancelDraft();
  }
  view_(m: Sms | null) {
    if (!m) return;
    if (m.kind === "draft") return this.newDraft(m.address, m.text, m);
    if (m.kind === "predefined") return this.newPredefined(m);
    this.cx.markRead(m);
    this.viewing = m;
  }
  reply(m: Sms | null) {
    if (!m || (m.kind !== "read" && m.kind !== "unread")) return;
    this.newDraft(m.address, "");
  }
  deleteMsg(m: Sms | null) {
    if (!m) return;
    this.cx.remove(m);
    if (this.viewing === m) this.viewing = null;
    this.msgSel = Math.max(0, Math.min(this.msgSel, this.list().length - 1));
  }
  // A character from the Numbers / Symbols softkeys (or the keyboard): written at the character
  // cursor; on a highlighted field it is added after the text.
  insert(c: string) {
    const d = this.draft;
    if (!d) return;
    const t = this.entry(d);
    if (!t.editing) t.start(d.vals[d.focus], true);
    t.caps = this.caps;
    if (d.focus === "msg" && this.used(d) >= this.limit(d) && t.pos >= (t.chars?.length ?? 0)) return;
    t.type(c);
  }
  caps = true;
  used(d: Draft) {
    return this.dv(d, "msg").length;
  }
  // 160 characters, the address included (PG p426).
  limit(d: Draft) {
    return d.kind === "sms" ? Math.max(0, SMS_MAX - this.dv(d, "to").length) : SMS_MAX;
  }

  // ================================================================================================
  // Softkeys
  // ================================================================================================
  softkeys(): Level {
    const blank = (): Softkey => ({ label: "", disabled: () => true });
    const k = (l: string, press?: () => void, extra: Partial<Softkey> = {}) => key(l, press, extra);
    const cx = this.cx;
    // The Numbers and Symbols levels.
    if (this.entryLevel === "num" || (this.dial?.focus === "num") || this.keypad) {
      const ks: Level = [];
      for (let i = 0; i < 10; i++) ks.push(k(String(i), () => this.digit(String(i))));
      if (this.entryLevel === "num") ks.push(k("Back", () => (this.entryLevel = null)), blank());
      else ks.push(k("*", () => this.digit("*")), k("#", () => this.digit("#")));
      return ks;
    }
    if (this.entryLevel === "sym") {
      const ks: Level = SYMBOLS.map((c) => k(c, () => this.insert(c)));
      ks.push(k("Back", () => (this.entryLevel = null)));
      return ks;
    }
    if (this.viewing) {
      const m = this.viewing;
      return [blank(), blank(), blank(), k("Reply", () => this.reply(m), { disabled: () => m.kind !== "read" && m.kind !== "unread" }), k("Delete", () => this.deleteMsg(m)), k("Close", () => (this.viewing = null)), blank(), blank(), blank(), blank(), blank(), blank()];
    }
    if (this.draft) {
      const d = this.draft;
      const pre = d.kind === "pre";
      return [
        blank(),
        blank(),
        blank(),
        pre ? blank() : k("Send", () => this.sendDraft(), { disabled: () => !this.dv(d, "to") || !this.dv(d, "msg") }),
        k("Delete", () => this.deleteDraft(), { disabled: () => !d.existing }),
        k("Save", () => this.saveDraft(), { disabled: () => (pre ? !this.dv(d, "title") && !this.dv(d, "msg") : !this.dv(d, "to") && !this.dv(d, "msg")) }),
        k("Cancel", () => this.cancelDraft()),
        blank(),
        k("Numbers", () => (this.entryLevel = "num")),
        k("Symbols", () => (this.entryLevel = "sym")),
        k("Predefined", () => (this.picker = { index: 0 }), { disabled: () => d.focus !== "msg" || pre || !cx.predefined().length }),
        k("Caps Lock", () => (this.caps = !this.caps), { on: () => this.caps }),
      ];
    }
    const toggle: Level = [
      null,
      null,
      k("Phone", () => this.setView("phone"), { on: () => this.view === "phone" }),
      k("SMS", () => this.setView("sms"), { on: () => this.view === "sms" }),
    ];
    if (this.view === "phone") {
      const st = cx.cockpit();
      const c = this.selectedContact();
      const ringingIn = cx.call?.dir === "in" && cx.call.phase === "ringing";
      return [
        ...toggle.slice(0, 1),
        c ? k("Edit", () => this.startEdit(c)) : null,
        toggle[2],
        toggle[3],
        c ? k("Call", () => this.callContact(c), { disabled: () => !cx.canCall() || !c.phone }) : null,
        k("Keypad", () => (this.keypad = true), { disabled: () => st !== "connected" }),
        k("Dial", () => this.openDial(), { disabled: () => !cx.canCall() }),
        k("Answer", () => cx.answer(), { disabled: () => !ringingIn }),
        k("Hold", () => cx.toggleHold(), { disabled: () => cx.call?.phase !== "connected" }),
        c ? k("Delete", () => this.deleteContact(c)) : null,
        k("Hangup", () => cx.hangup(), { disabled: () => !cx.call || cx.hold || (cx.call.dir === "in" && cx.call.phase === "ringing" ? false : false) }),
        null,
      ];
    }
    // Text messaging.
    if (this.arrange) {
      const b = () => (this.arrange = false);
      return [
        null,
        null,
        null,
        k("Inbox", () => this.toggleShow("in"), { on: () => this.show.in }),
        k("Outbox", () => this.toggleShow("out"), { on: () => this.show.out }),
        k("Drafts", () => this.toggleShow("draft"), { on: () => this.show.draft }),
        null,
        k("Time", () => (this.sort = "time"), { on: () => this.sort === "time" }),
        k("Type", () => (this.sort = "type"), { on: () => this.sort === "type" }),
        k("Address", () => (this.sort = "address"), { on: () => this.sort === "address" }),
        k("Back", b),
        null,
      ];
    }
    const m = this.selectedMsg();
    if (this.predefMode) {
      return [null, null, toggle[2], toggle[3], k("New", () => this.newPredefined()), k("View", () => this.view_(m), { disabled: () => !m }), null, k("Delete", () => this.deleteMsg(m), { disabled: () => !m }), null, null, k("Back", () => ((this.predefMode = false), (this.cursor = false))), null];
    }
    const received = !!m && (m.kind === "read" || m.kind === "unread");
    return [
      null,
      null,
      toggle[2],
      toggle[3],
      k("New", () => this.newDraft(), { disabled: () => cx.stored().length >= MAX_MESSAGES }),
      k("View", () => this.view_(m), { disabled: () => !m }),
      k("Reply", () => this.reply(m), { disabled: () => !received }),
      k("Delete", () => this.deleteMsg(m), { disabled: () => !m }),
      k("MRK Read", () => m && cx.markRead(m), { disabled: () => m?.kind !== "unread" }),
      k("Arrange", () => (this.arrange = true)),
      null,
      null,
    ];
  }
  toggleShow(b: "in" | "out" | "draft") {
    this.show[b] = !this.show[b];
    this.predefMode = false;
    this.msgSel = 0;
    this.msgFirst = 0;
  }
  digit(c: string) {
    if (this.dial?.focus === "num") {
      this.dial.num.type(c);
      return;
    }
    if (this.keypad) return this.cx.dtmf(c);
    if (this.entryLevel === "num") this.insert(c);
  }

  // ================================================================================================
  // Menus
  // ================================================================================================
  menu(): Menu | null {
    const cx = this.cx;
    if (this.view === "phone") {
      const c = this.selectedContact();
      const ringingIn = cx.call?.dir === "in" && cx.call.phase === "ringing";
      return new Menu("Page Menu", [
        { label: "Dial a Phone Call", enabled: cx.canCall(), action: () => this.openDial() },
        { label: "Answer Incoming Call", enabled: ringingIn, action: () => cx.answer() },
        { label: "Put Current Call On Hold", enabled: cx.call?.phase === "connected", action: () => cx.toggleHold() },
        { label: "Hang Up Cockpit Phone", enabled: !!cx.call && !cx.hold, action: () => cx.hangup() },
        { label: cx.callAlerts ? "Disable Incoming Call Alerts" : "Enable Incoming Call Alerts", action: () => ((cx.callAlerts = !cx.callAlerts), cx.save()) },
        { label: cx.enabled ? "Disable Iridium Transmission" : "Enable Iridium Transceiver", action: () => ((cx.enabled = !cx.enabled), cx.enabled || cx.hangup(), cx.save()) },
        { label: "Call Selected Contact", enabled: !!c?.phone && cx.canCall(), action: () => this.callContact(c) },
        { label: "Send SMS Text To Contact Email", enabled: !!c?.email, action: () => (this.setView("sms"), this.newDraft(c!.email)) },
      ]);
    }
    const m = this.selectedMsg();
    const items: { label: string; enabled?: boolean; action?: () => void }[] = [
      { label: "Draft New Message", action: () => this.newDraft() },
      { label: "View Selected Message", enabled: !!m && !this.viewing, action: () => this.view_(m) },
      { label: "Reply To Message", enabled: !!(this.viewing ?? m) && ["read", "unread"].includes((this.viewing ?? m)!.kind), action: () => this.reply(this.viewing ?? m) },
      { label: "Close Message", enabled: !!this.viewing, action: () => (this.viewing = null) },
      { label: "Delete Selected Message", enabled: !!(this.viewing ?? m), action: () => this.deleteMsg(this.viewing ?? m) },
      { label: "Mark Selected Message As Read", enabled: m?.kind === "unread", action: () => m && cx.markRead(m) },
      { label: "Mark All New Messages As Read", enabled: cx.unread() > 0, action: () => this.confirmMarkAll() },
      { label: "Delete All Messages In List", enabled: this.list().length > 0, action: () => this.confirmDeleteAll() },
      { label: this.show.in ? "Hide Inbox Messages" : "Show Inbox Messages", action: () => this.toggleShow("in") },
      { label: this.show.out ? "Hide Outbox Messages" : "Show Outbox Messages", action: () => this.toggleShow("out") },
      { label: this.show.draft ? "Hide Draft Messages" : "Show Draft Messages", action: () => this.toggleShow("draft") },
    ];
    if (this.sort !== "time") items.push({ label: "Sort By Date/Time", action: () => (this.sort = "time") });
    if (this.sort !== "type") items.push({ label: "Sort By Type", action: () => (this.sort = "type") });
    if (this.sort !== "address") items.push({ label: "Sort By Address", action: () => (this.sort = "address") });
    items.push({ label: "Edit Predefined Messages", action: () => ((this.predefMode = true), (this.msgSel = 0), (this.msgFirst = 0)) });
    items.push({ label: cx.popups ? "Disable New Message Popups" : "Enable New Message Popups", action: () => ((cx.popups = !cx.popups), cx.save()) });
    if (this.predefMode) items.push({ label: "Draft New Predefined Message", action: () => this.newPredefined() });
    if (this.draft) items.push({ label: "Cancel Drafting Message", action: () => this.cancelDraft() });
    const mm = new Menu("Page Menu", items);
    return mm;
  }
  confirmMarkAll() {
    this.confirm = new Confirm("Confirm", "Mark all new messages as read?", ["YES", "NO"], (i) => {
      this.confirm = null;
      if (i === 0) for (const m of this.cx.msgs) if (m.kind === "unread") m.kind = "read";
      this.cx.save();
    }, 640, 330, 340);
  }
  confirmDeleteAll() {
    this.confirm = new Confirm("Confirm", "Delete all messages in the list?", ["YES", "NO"], (i) => {
      this.confirm = null;
      if (i !== 0) return;
      const l = new Set(this.list());
      this.cx.msgs = this.cx.msgs.filter((m) => !l.has(m));
      this.cx.save();
      this.msgSel = 0;
    }, 640, 330, 340);
  }

  // ================================================================================================
  // Knobs and keys
  // ================================================================================================
  handle(ev: GduEvent): boolean {
    if (this.confirm) {
      if (ev.kind === "key" && ev.key.startsWith("SK")) return false;
      return this.confirm.handle(ev);
    }
    if (ev.kind === "key" && ev.key.startsWith("SK")) return false;
    if (ev.kind === "knob" && (ev.knob === "RANGE" || ev.knob === "PAN_X" || ev.knob === "PAN_Y")) return false;
    if (this.view === "phone") return this.handlePhone(ev);
    return this.handleSms(ev);
  }
  private charOf(ev: GduEvent): string | null {
    if (ev.kind !== "key") return null;
    const k = ev.key as string;
    return k.startsWith("CHAR_") ? k.slice(5) : null;
  }
  private handlePhone(ev: GduEvent): boolean {
    const cx = this.cx;
    const ch = this.charOf(ev);
    // The Phone Call window.
    if (this.dial) {
      const d = this.dial;
      if (ev.kind === "key" && ev.key === "FMS_PUSH") return (this.dial = null), true;
      if (d.focus === "net") {
        if (ev.kind === "key" && ev.key === "ENT") {
          d.focus = "num";
          if (!d.num.editing) d.num.start("", true);
          return true;
        }
        if (ev.kind === "key" && ev.key === "CLR") return (this.dial = null), true;
        if (ev.kind === "knob" && ev.knob === "FMS_OUTER" && ev.delta > 0) return (d.focus = "num"), d.num.editing || d.num.start("", true), true;
        return true; // only Iridium to choose
      }
      if (d.focus === "num") {
        if (ch !== null) return d.num.type(ch), true;
        if (ev.kind === "knob" && ev.knob === "FMS_INNER") return d.num.spin(ev.delta), true;
        if (ev.kind === "knob" && ev.knob === "FMS_OUTER") return d.num.move(ev.delta), true;
        if (ev.kind === "key" && ev.key === "CLR") return d.num.erase(), true;
        if (ev.kind === "key" && ev.key === "ENT") return (d.focus = d.num.value() ? "ok" : "num"), true;
        return true;
      }
      // OK / Cancel.
      if (ev.kind === "knob") {
        const order: ("num" | "ok" | "cancel")[] = ["num", "ok", "cancel"];
        const i = Math.max(0, Math.min(2, order.indexOf(d.focus as any) + Math.sign(ev.delta)));
        d.focus = order[i];
        return true;
      }
      if (ev.kind === "key" && ev.key === "ENT") {
        if (d.focus === "ok") cx.dial(d.num.value());
        this.dial = null;
        return true;
      }
      if (ev.kind === "key" && ev.key === "CLR") return (this.dial = null), true;
      return true;
    }
    if (this.keypad) {
      if (ch !== null && /[0-9*#]/.test(ch)) return cx.dtmf(ch), true;
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH" || ev.key === "ENT")) return (this.keypad = false), true;
      if (cx.call?.phase !== "connected") this.keypad = false;
      return ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER");
    }
    // Contact Details editing.
    if (this.edit) {
      const e = this.edit;
      const t = this.editEntry();
      if (ev.kind === "key" && ev.key === "FMS_PUSH") return (this.edit = null), true;
      if (t) {
        // A typed character (controller keys) replaces a highlighted field, else writes at the cursor.
        if (ch !== null) {
          if (!t.editing) t.start("", true);
          t.type(ch);
          return true;
        }
        if (ev.kind === "knob" && ev.knob === "FMS_INNER") {
          if (!t.editing) t.begin(e.vals[e.field]);
          else t.spin(ev.delta);
          return true;
        }
        if (ev.kind === "knob" && ev.knob === "FMS_OUTER") {
          if (t.editing) t.move(ev.delta);
          else this.editMove(e.field + Math.sign(ev.delta));
          return true;
        }
        if (ev.kind === "key" && ev.key === "CLR") {
          if (t.editing) t.erase();
          else this.edit = null;
          return true;
        }
        // ENT accepts the field; the cursor moves to the next field (after Email: Save).
        if (ev.kind === "key" && ev.key === "ENT") return this.editMove(e.field + 1), true;
        return true;
      }
      // Save / Cancel buttons.
      if (ev.kind === "knob") return this.editMove(e.field + Math.sign(ev.delta)), true;
      if (ev.kind === "key" && ev.key === "ENT") {
        if (e.field === 3) this.saveEdit();
        else this.edit = null;
        return true;
      }
      if (ev.kind === "key" && ev.key === "CLR") return (this.edit = null), true;
      return true;
    }
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      this.cursor = !this.cursor;
      if (this.cursor) this.ctSel = Math.min(this.ctSel, this.cx.contacts.length);
      return true;
    }
    if (!this.cursor) return false;
    const rows = this.contactRows();
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      this.ctSel = Math.max(0, Math.min(rows.length - 1, this.ctSel + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      const c = rows[this.ctSel];
      this.startEdit(c ?? null);
      return true;
    }
    if (ev.kind === "key" && ev.key === "CLR") {
      const c = rows[this.ctSel];
      if (c) this.deleteContact(c);
      return true;
    }
    return false;
  }

  private handleSms(ev: GduEvent): boolean {
    const ch = this.charOf(ev);
    if (this.picker) {
      const list = this.cx.predefined();
      if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
        this.picker.index = Math.max(0, Math.min(list.length - 1, this.picker.index + Math.sign(ev.delta)));
        return true;
      }
      if (ev.kind === "key" && ev.key === "ENT") {
        const p = list[this.picker.index];
        this.picker = null;
        // The text goes in at the character cursor (after the text when the field is only
        // highlighted); the field is left being edited, for the knobs, until ENT (PG p432).
        if (p && this.draft) {
          const d = this.draft;
          const t = d.ents.msg;
          const cur = this.dv(d, "msg");
          const at = t.editing ? Math.min(t.pos, cur.length) : cur.length;
          const s = (cur.slice(0, at) + p.text + cur.slice(at)).slice(0, this.limit(d));
          d.focus = "msg";
          t.start(s, false);
          t.pos = Math.min(s.length, at + p.text.length, t.max - 1);
        }
        return true;
      }
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) return (this.picker = null), true;
      return true;
    }
    if (this.viewing) {
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH" || ev.key === "ENT")) return (this.viewing = null), true;
      return ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER");
    }
    if (this.draft) {
      const d = this.draft;
      const t = this.entry(d);
      t.caps = this.caps;
      const fields = this.draftFields(d);
      if (ch !== null) {
        this.insert(this.caps || !/[A-Z]/.test(ch) ? ch : ch.toLowerCase());
        return true;
      }
      // Small knob: the first click starts spelling on the first character, then spells it.
      if (ev.kind === "knob" && ev.knob === "FMS_INNER") {
        if (!t.editing) {
          if (d.focus === "msg" && !d.vals.msg && this.limit(d) <= 0) return true;
          t.begin(d.vals[d.focus]);
          return true;
        }
        if (d.focus === "msg" && this.used(d) >= this.limit(d) && t.pos >= (t.chars?.length ?? 0)) return true;
        t.spin(ev.delta);
        return true;
      }
      // Large knob: character to character while spelling, else between the two fields.
      if (ev.kind === "knob" && ev.knob === "FMS_OUTER") {
        if (t.editing) {
          if (!(ev.delta > 0 && d.focus === "msg" && t.pos >= (t.chars?.length ?? 0) && this.used(d) >= this.limit(d))) t.move(ev.delta);
        } else {
          const i = Math.max(0, Math.min(fields.length - 1, fields.indexOf(d.focus) + Math.sign(ev.delta)));
          d.focus = fields[i];
        }
        return true;
      }
      if (ev.kind === "key" && ev.key === "CLR") {
        if (t.editing) t.erase();
        return true;
      }
      // ENT accepts the field; the cursor goes on to Message (it stays there after Message).
      if (ev.kind === "key" && ev.key === "ENT") {
        this.accept(d);
        const i = fields.indexOf(d.focus);
        if (i < fields.length - 1) d.focus = fields[i + 1];
        return true;
      }
      if (ev.kind === "key" && ev.key === "FMS_PUSH") return true;
      return true;
    }
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      this.cursor = !this.cursor;
      this.msgSel = Math.max(0, Math.min(this.msgSel, this.list().length - 1));
      return true;
    }
    if (!this.cursor) return false;
    const list = this.list();
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      this.msgSel = Math.max(0, Math.min(list.length - 1, this.msgSel + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      this.view_(list[this.msgSel] ?? null);
      return true;
    }
    return false;
  }

  // ================================================================================================
  // Drawing
  // ================================================================================================
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    if (this.view === "phone") this.drawPhone(ctx, now);
    else this.drawSms(ctx, now);
    if (this.confirm) this.confirm.draw(ctx);
  }

  private drawPhone(ctx: Ctx, now: number) {
    const cx = this.cx;
    // Phone Status.
    const PX = 157, PY = 73, PW = 424, PHh = 410;
    box(ctx, PX, PY, PW, PHh, "Phone Status", "#202427");
    ctx.save();
    ctx.beginPath();
    ctx.rect(PX + 2, PY + 6, PW - 4, PHh - 8);
    ctx.clip();
    aircraft(ctx, 369, PY + 26, PY + PHh);
    ctx.restore();
    const ck = cx.cockpit(), ex = cx.external();
    const lineKind = cx.line();
    if (lineKind !== "none") connectionLine(ctx, [[227, 243], [227, 177], [313, 177]], lineKind);
    text(ctx, "Cockpit", 369, 148, UI.label, SIZE.small, "center");
    drawCockpitPhone(ctx, 369, 175, ck);
    text(ctx, phoneStateText(ck, "cockpit"), 369, 203, UI.value, SIZE.label, "center", 500);
    text(ctx, "Iridium 1", 227, 257, UI.label, SIZE.small, "center");
    signalBars(ctx, 209, 273, cx.registered && cx.enabled && cx.powered() ? cx.bars() : 0);
    drawIridiumPhone(ctx, 227, 303, ex);
    text(ctx, phoneStateText(ex, "external"), 227, ex === "datatx" ? 330 : 332, ex === "datatx" ? PH.green : UI.value, ex === "datatx" ? SIZE.small : SIZE.label, "center", 500);
    // Volume Out: the cockpit's outgoing level.
    box(ctx, PX, 500, PW, 95, "Volume Out", "#202427");
    text(ctx, "Cockpit", PX + 6, 514, UI.label, SIZE.small, "left");
    const lit = Math.round(cx.levelOut * 20);
    for (let i = 0; i < 20; i++) {
      const x = 183 + i * 10.8;
      roundRect(ctx, x, 528, 8, 18, 3, i < lit ? (i < 15 ? PH.green : i < 18 ? "#e8e03a" : "#ff4a2a") : undefined, "#c9cfd3", 1);
    }
    text(ctx, "___%", 410, 538, UI.value, SIZE.label, "left");
    // Contact Details.
    const CX = 590, CW = 428;
    box(ctx, CX, 73, CW, 120, "Contact Details", "#202427");
    const e = this.edit;
    const sel = e?.contact ?? this.selectedContact();
    const labels = ["Name", "Phone Number", "Email"];
    labels.forEach((l, i) => text(ctx, l, CX + 6, 92 + i * 21, UI.label, SIZE.small, "left"));
    if (e) {
      e.ents.forEach((t, i) => {
        const y = 92 + i * 21;
        line(ctx, i === 0 ? CX + 60 : i === 1 ? CX + 120 : CX + 60, y + 9, CX + CW - 10, y + 9, "#9aa3a8", 1);
        if (e.field === i && t.editing) t.drawLine(ctx, CX + CW - 12, y, SIZE.label, UI.cyan, 0, "right");
        else {
          const v = this.editValue(i);
          if (e.field === i) {
            rect(ctx, CX + (i === 1 ? 120 : 60), y - 10, CW - (i === 1 ? 130 : 70), 20, UI.cyan);
            text(ctx, v, CX + CW - 12, y, "#000", SIZE.label, "right");
          } else text(ctx, v, CX + CW - 12, y, UI.cyan, SIZE.label, "right");
        }
      });
      button(ctx, "Save", CX + 50, 167, e.field === 3, true, SIZE.label);
      button(ctx, "Cancel", CX + CW - 120, 167, e.field === 4, true, SIZE.label);
    } else if (sel) {
      [sel.name, sel.phone, sel.email].forEach((v, i) => text(ctx, v, CX + CW - 12, 92 + i * 21, UI.value, SIZE.label, "right"));
    }
    // Contacts.
    box(ctx, CX, 211, CW, 514, "Contacts", "#202427");
    text(ctx, "Saved", CX + CW / 2, 226, UI.label, SIZE.small, "center");
    line(ctx, CX + 8, 234, CX + CW - 8, 234, "#9aa3a8", 1);
    const rows = this.contactRows();
    const vis = 20;
    this.ctFirst = scrollFirst(this.ctSel, rows.length, vis, this.ctFirst);
    rows.slice(this.ctFirst, this.ctFirst + vis).forEach((c, k) => {
      const i = this.ctFirst + k;
      const y = 250 + k * 22;
      const label = c ? c.name : "New Entry";
      const isSel = i === this.ctSel;
      if (isSel && this.cursor && !e) {
        rect(ctx, CX + 18, y - 11, measure(ctx, label, SIZE.label, 500) + 8, 22, UI.cyan);
        text(ctx, label, CX + 22, y, "#000", SIZE.label, "left", 500);
      } else text(ctx, label, CX + 22, y, !c && !this.cursor ? UI.cyan : UI.value, SIZE.label, "left", 500);
    });
    scrollbar(ctx, CX + CW - 10, 240, 440, rows.length, vis, this.ctFirst);
    text(ctx, "Contacts Used", CX + CW - 108, 705, UI.label, SIZE.small, "right");
    text(ctx, String(cx.contacts.length), CX + CW - 66, 705, UI.value, SIZE.label, "right", 500);
    text(ctx, "/ 250", CX + CW - 14, 706, UI.label, SIZE.small, "right");
    // The Phone Call window.
    if (this.dial) this.drawDial(ctx, now);
    void now;
  }

  private drawDial(ctx: Ctx, _now: number) {
    const d = this.dial!;
    const x = 726, y = 289, w = 294, h = 224;
    windowFrame(ctx, x, y, w, h, "Phone Call");
    rect(ctx, x + 22, y + 34, w - 40, 160, "#1f2326");
    text(ctx, "Phone To Call", x + 30, y + 50, UI.label, SIZE.small, "left");
    if (d.focus === "net") {
      rect(ctx, x + w / 2 - 36, y + 59, 76, 22, UI.cyan);
      text(ctx, "Iridium", x + w / 2 + 2, y + 70, "#000", SIZE.label, "center", 500);
    } else text(ctx, "Iridium", x + w / 2 + 2, y + 70, UI.value, SIZE.label, "center", 500);
    text(ctx, "Enter Phone Number", x + 30, y + 92, UI.label, SIZE.small, "left");
    const nx = x + 30, ny = y + 113;
    if (d.focus === "num") d.num.drawLine(ctx, nx, ny, SIZE.label, UI.cyan);
    else {
      const v = d.num.value();
      text(ctx, v, nx, ny, UI.cyan, SIZE.label, "left");
    }
    // The rest of the number field as underscores.
    const used = measure(ctx, d.num.value() + (d.focus === "num" ? " " : ""), SIZE.label);
    let ux = nx + used + 2;
    while (ux < x + w - 48) {
      text(ctx, "_", ux, ny + 1, UI.cyan, SIZE.label, "left");
      ux += 9;
    }
    line(ctx, x + 30, y + 134, x + w - 26, y + 134, "#8e9ba3", 1);
    button(ctx, "OK", x + 42, y + 160, d.focus === "ok", !!d.num.value(), SIZE.label);
    button(ctx, "Cancel", x + w - 106, y + 160, d.focus === "cancel", true, SIZE.label);
  }

  // ---- Text Messaging ----------------------------------------------------------------------------------
  private drawSms(ctx: Ctx, now: number) {
    const cx = this.cx;
    const BX = 165, BY = 68, BW = 847, BH = 591;
    box(ctx, BX, BY, BW, BH, "SMS Text Messages", "#202427");
    text(ctx, "Type", BX + 8, 87, UI.label, SIZE.small, "left");
    text(ctx, this.predefMode ? "Title" : "Address", 229, 87, UI.label, SIZE.small, "left");
    text(ctx, "Date / Time", 806, 87, UI.label, SIZE.small, "left");
    line(ctx, 226, 95, 1000, 95, "#9aa3a8", 1);
    const list = this.list();
    const vis = 11, rh = 46;
    if (this.msgSel >= list.length) this.msgSel = Math.max(0, list.length - 1);
    this.msgFirst = scrollFirst(this.msgSel, list.length, vis, this.msgFirst);
    list.slice(this.msgFirst, this.msgFirst + vis).forEach((m, k) => {
      const i = this.msgFirst + k;
      const y = 98 + k * rh;
      const hl = this.cursor && i === this.msgSel && !this.draft && !this.viewing;
      if (hl) rect(ctx, 172, y + 1, 822, rh - 3, "#4a6f78");
      smsSymbol(ctx, 196, y + 23, m.kind);
      const head = this.predefMode ? m.title ?? "" : m.address || "(no address)";
      if (hl) {
        rect(ctx, 227, y + 4, measure(ctx, head, SIZE.label, 500) + 6, 20, UI.cyan);
        text(ctx, head, 230, y + 14, "#000", SIZE.label, "left", 500);
      } else text(ctx, head, 230, y + 14, UI.cyan, SIZE.label, "left", 500);
      const prev = (this.predefMode ? m.text.toUpperCase() : m.text).replace(/\s+/g, " ");
      let p = prev;
      const maxW = 760;
      if (measure(ctx, p, SIZE.small + 1) > maxW) {
        while (p.length && measure(ctx, p + "…", SIZE.small + 1) > maxW) p = p.slice(0, -1);
        p += "…";
      }
      text(ctx, p, 230, y + 34, PREVIEW, SIZE.small + 1, "left");
      const [tm, ap] = smsTime(this.app, m.time);
      const date = smsDate(this.app, m.time);
      const apW = measure(ctx, ap, 11, 500);
      text(ctx, ap, 975, y + 15, UI.value, 11, "right", 500);
      text(ctx, tm, 975 - apW - 1, y + 14, UI.value, SIZE.label, "right", 500);
      text(ctx, date, 975 - apW - 1 - measure(ctx, tm, SIZE.label, 500) - 12, y + 14, UI.value, SIZE.label, "right", 500);
      line(ctx, 172, y + rh - 1, 994, y + rh - 1, "#3a4246", 1);
    });
    scrollbar(ctx, 1000, 100, 500, list.length, vis, this.msgFirst);
    // Footer.
    text(ctx, "Viewing", BX + 8, 642, UI.label, SIZE.small, "left");
    text(ctx, this.viewingLabel(), BX + 72, 641, UI.value, SIZE.label, "left", 500);
    text(ctx, "Sorting By", 470, 642, UI.label, SIZE.small, "left");
    text(ctx, this.sort === "time" ? "Date / Time" : this.sort === "type" ? "Type" : "Address", 563, 641, UI.value, SIZE.label, "left", 500);
    text(ctx, "Message(s)", 1004, 642, UI.label, SIZE.small, "right");
    text(ctx, String(list.length), 1004 - measure(ctx, "Message(s)", SIZE.small) - 14, 641, UI.value, SIZE.label, "right", 500);
    // Notices.
    box(ctx, BX, 672, BW, 50, "Notices", "#202427");
    const nNew = cx.unread();
    text(ctx, String(nNew), 182, 700, UI.value, SIZE.label, "left", 500);
    text(ctx, "New", 182 + measure(ctx, String(nNew), SIZE.label, 500) + 6, 701, UI.label, SIZE.small, "left");
    const usedN = cx.stored().length;
    text(ctx, "/250", 1004, 701, UI.label, SIZE.small, "right");
    text(ctx, String(usedN), 972, 700, UI.value, SIZE.label, "right", 500);
    text(ctx, "Used", 972 - measure(ctx, String(usedN), SIZE.label, 500) - 10, 701, UI.label, SIZE.small, "right");
    if (this.draft) this.drawDraft(ctx, now);
    if (this.viewing) drawSmsView(ctx, this.app, this.viewing);
    if (this.picker) this.drawPicker(ctx);
  }

  private drawDraft(ctx: Ctx, _now: number) {
    const d = this.draft!;
    const x = 620, y = 254, w = 398, h = 286;
    windowFrame(ctx, x, y, w, h, d.kind === "sms" ? "SMS Text Message Draft" : "Predefined SMS Text Message");
    const top = d.kind === "sms" ? "to" : "title";
    innerBox(ctx, x + 18, y + 32, w - 36, 60, d.kind === "sms" ? "To" : "Title");
    innerBox(ctx, x + 18, y + 110, w - 36, 142, "Message");
    const topEntry = d.ents[top];
    const topVal = this.dv(d, top);
    const tx = x + 30, ty = y + 66;
    if (d.focus === top) {
      if (topEntry.editing) topEntry.drawLine(ctx, tx, ty, SIZE.label, UI.cyan);
      else {
        rect(ctx, x + 26, ty - 10, w - 52, 20, UI.cyan);
        text(ctx, topVal, tx, ty, "#000", SIZE.label, "left");
      }
    } else text(ctx, topVal, tx, ty, UI.cyan, SIZE.label, "left");
    const mx = x + 28, my = y + 136, mw = w - 60;
    const msg = this.dv(d, "msg");
    if (d.focus === "msg") {
      if (d.ents.msg.editing) d.ents.msg.drawWrapped(ctx, mx, my, mw, 20, SIZE.label, UI.value);
      else {
        const lines = wrapPlain(ctx, msg, mw, SIZE.label);
        if (!msg) rect(ctx, x + 26, my - 10, w - 52, 20, UI.cyan);
        lines.forEach((l, i) => {
          if (msg) rect(ctx, mx - 2, my - 10 + i * 20, measure(ctx, l, SIZE.label) + 4, 20, UI.cyan);
          text(ctx, l, mx, my + i * 20, "#000", SIZE.label, "left");
        });
      }
    } else wrapPlain(ctx, msg, mw, SIZE.label).forEach((l, i) => text(ctx, l, mx, my + i * 20, UI.value, SIZE.label, "left"));
    text(ctx, "Used", x + w - 92, y + h - 18, UI.label, SIZE.small, "right");
    text(ctx, String(this.used(d)), x + w - 52, y + h - 19, UI.value, SIZE.label, "right", 500);
    text(ctx, "/ 160", x + w - 12, y + h - 18, UI.label, SIZE.small, "right");
  }

  private drawPicker(ctx: Ctx) {
    const list = this.cx.predefined();
    const x = 300, y = 300, w = 320;
    const n = Math.min(8, list.length);
    const h = 44 + n * 24 + 10;
    windowFrame(ctx, x, y, w, h, "Predefined Messages");
    const first = scrollFirst(this.picker!.index, list.length, n, 0);
    list.slice(first, first + n).forEach((m, k) => {
      const i = first + k;
      const yy = y + 44 + k * 24;
      const sel = i === this.picker!.index;
      if (sel) rect(ctx, x + 12, yy - 11, w - 24, 22, UI.cyan);
      text(ctx, m.title ?? "", x + 18, yy, sel ? "#000" : UI.value, SIZE.label, "left", 500);
    });
  }
}

// The message view window ("New SMS Text Message"), over the Text Messaging page or any other page.
export function drawSmsView(ctx: Ctx, app: App, m: Sms) {
  const x = 620, y = 254, w = 398, h = 286;
  windowFrame(ctx, x, y, w, h, "New SMS Text Message");
  const received = m.kind === "read" || m.kind === "unread";
  innerBox(ctx, x + 18, y + 32, w - 36, 60, received ? "From" : "To");
  text(ctx, m.address, x + 30, y + 66, UI.value, SIZE.label, "left");
  innerBox(ctx, x + 18, y + 110, w - 36, 142, "Message");
  wrapPlain(ctx, m.text, w - 60, SIZE.label).forEach((l, i) => text(ctx, l, x + 28, y + 136 + i * 20, UI.value, SIZE.label, "left"));
  const [tm, ap] = smsTime(app, m.time);
  const date = smsDate(app, m.time);
  const label = received ? "Sent" : m.kind === "sent" ? "Sent" : m.kind === "sending" ? "Sending" : m.kind === "failed" ? "Failed" : "Saved";
  const right = x + w - 12;
  text(ctx, date, right, y + h - 18, UI.value, SIZE.label, "right", 500);
  const dw = measure(ctx, date, SIZE.label, 500) + 8;
  text(ctx, ap, right - dw, y + h - 17, UI.value, 11, "right", 500);
  const aw = measure(ctx, ap, 11, 500) + 1;
  text(ctx, tm, right - dw - aw, y + h - 18, UI.value, SIZE.label, "right", 500);
  text(ctx, label, right - dw - aw - measure(ctx, tm, SIZE.label, 500) - 10, y + h - 17, UI.label, SIZE.small, "right");
}

// The aircraft outline behind the phones: fuselage up the middle, the wings at the bottom.
function aircraft(ctx: Ctx, cx: number, top: number, bottom: number) {
  const fw = 66;
  ctx.save();
  // Wings.
  const wy = top + 300;
  const wg = ctx.createLinearGradient(0, wy, 0, bottom);
  wg.addColorStop(0, "rgba(200,215,222,0.55)");
  wg.addColorStop(0.25, "rgba(90,105,112,0.35)");
  wg.addColorStop(1, "rgba(30,36,40,0.1)");
  ctx.fillStyle = wg;
  ctx.beginPath();
  ctx.moveTo(cx - fw, wy);
  ctx.lineTo(cx - 240, wy + 50);
  ctx.lineTo(cx - 240, bottom);
  ctx.lineTo(cx + 240, bottom);
  ctx.lineTo(cx + 240, wy + 50);
  ctx.lineTo(cx + fw, wy);
  ctx.closePath();
  ctx.fill();
  // Fuselage.
  const g = ctx.createLinearGradient(cx - fw, 0, cx + fw, 0);
  g.addColorStop(0, "rgba(170,190,198,0.6)");
  g.addColorStop(0.12, "#2a3135");
  g.addColorStop(0.5, "#1b2023");
  g.addColorStop(0.88, "#2a3135");
  g.addColorStop(1, "rgba(170,190,198,0.6)");
  ctx.fillStyle = g;
  ctx.beginPath();
  ctx.moveTo(cx - fw, bottom);
  ctx.lineTo(cx - fw, top + 90);
  ctx.bezierCurveTo(cx - fw, top + 20, cx - fw * 0.5, top, cx, top);
  ctx.bezierCurveTo(cx + fw * 0.5, top, cx + fw, top + 20, cx + fw, top + 90);
  ctx.lineTo(cx + fw, bottom);
  ctx.closePath();
  ctx.fill();
  ctx.restore();
}
