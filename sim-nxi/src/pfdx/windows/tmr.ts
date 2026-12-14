// The References window (Tmr/Ref softkey): the generic timer, the V-speed bugs and the minimums
// (PG p49-50, p72; CRG p1, p6). It opens with the cursor on the timer. The large FMS knob moves
// field to field (stopping at the ends); the small knob acts on the field under the cursor:
//  - the timer (HH:MM:SS): the first click starts the edit on the first digit, the small knob then
//    spells the digit and the large knob moves between digits; ENT accepts and moves to Up/Dn;
//  - Up/Dn: the small knob opens the UP/DOWN list; ENT selects and moves to Start?;
//  - Start? / Stop? / Reset?: ENT presses it (start, stop, reset), the cursor stays;
//  - a V-speed: 1 kt a click, an asterisk once it differs from the default; ENT moves on to its
//    On/Off, where the small knob clockwise turns the bug on and anticlockwise off;
//  - MINS: Off / BARO / TEMP COMP (the list stops at its ends), then the altitude (10 ft a click,
//    0-16,000 ft) and for TEMP COMP the airport temperature (-59 to +59 C).
// CLR cancels an edit or an open list, otherwise closes the window (as do Tmr/Ref and FMS push).
// MENU: All References On / All References Off / Restore Defaults.
import type { App } from "../../app";
import type { GduEvent } from "../../gdu/events";
import type { Ctx } from "../../gdu/draw";
import { COL, line } from "../../gdu/draw";
import { drawPfdWindowFrame, PfdWindow } from "../../pfd/windows";
import { factoryVspeeds } from "../../sys/refs";
import { Cursor, Field } from "../../pages/fields";
import { tempCompensated } from "../alerter";
import { PageMenu, optionField, txt, valueField, width } from "./common";

export function referencesWindow(app: App): PfdWindow {
  const s = app.sys;
  const r = s.refs;
  r.timerShown = true;
  let menu: PageMenu | null = null;
  // The direction chosen for the next start (the running timer flips to Up after zero).
  let down = r.timerDown;
  // Timer entry: H H : M M : S S, digit by digit.
  let edit: number[] | null = null;
  let editAt = 0;
  // The UP/DOWN list (open while choosing the direction): 0 Up, 1 Dn.
  let dirList: number | null = null;

  const hms = (secs: number) => {
    const t = Math.max(0, Math.floor(secs));
    return [Math.floor(t / 36000) % 10, Math.floor(t / 3600) % 10, Math.floor((t % 3600) / 600), Math.floor((t % 600) / 60), Math.floor((t % 60) / 10), t % 10];
  };
  const fromDigits = (d: number[]) => (d[0] * 10 + d[1]) * 3600 + (d[2] * 10 + d[3]) * 60 + d[4] * 10 + d[5];
  const maxDigit = [9, 9, 5, 9, 5, 9];
  const btnState = (): "Start?" | "Stop?" | "Reset?" => (r.timerRunning ? "Stop?" : r.timerStopped ? "Reset?" : "Start?");

  const timeField: Field = {
    id: "time",
    editing: () => edit !== null,
    cancel: () => (edit = null),
    inner(d) {
      if (r.timerRunning) return true; // a running timer is stopped before it is set
      if (!edit) {
        edit = hms(r.timerSeconds);
        editAt = 0;
        return true;
      }
      edit[editAt] = (edit[editAt] + Math.sign(d) + maxDigit[editAt] + 1) % (maxDigit[editAt] + 1);
      return true;
    },
    outer(d) {
      if (!edit) return false;
      editAt = Math.max(0, Math.min(5, editAt + Math.sign(d)));
      return true;
    },
    ent() {
      if (edit) {
        r.timerSeconds = fromDigits(edit);
        r.timerStart = r.timerSeconds;
        r.timerStopped = false;
        edit = null;
      }
      return false; // on to Up/Dn
    },
    clr() {
      if (!edit) return false;
      edit = null;
      return true;
    },
  };
  const dirField: Field = {
    id: "dir",
    editing: () => dirList !== null,
    cancel: () => (dirList = null),
    inner(d) {
      if (dirList === null) dirList = down ? 1 : 0;
      else dirList = Math.max(0, Math.min(1, dirList + Math.sign(d)));
      return true;
    },
    outer: () => dirList !== null, // the list is open: the large knob does not leave the field
    ent() {
      if (dirList !== null) {
        down = dirList === 1;
        dirList = null;
        if (!r.timerRunning) r.timerDown = down && r.timerSeconds > 0;
      }
      return false; // on to Start?
    },
    clr() {
      if (dirList === null) return false;
      dirList = null;
      return true;
    },
  };
  const btnField: Field = {
    id: "btn",
    inner: () => true,
    ent() {
      const b = btnState();
      if (b === "Start?") {
        r.timerDown = down && r.timerSeconds > 0;
        r.timerStart = r.timerSeconds; // what Reset? returns to
        r.timerRunning = true;
      } else if (b === "Stop?") {
        r.timerRunning = false;
        r.timerStopped = true;
      } else {
        // Reset: back to the time that was set (zero when none was) and Start?.
        r.timerSeconds = r.timerStart;
        r.timerDown = down && r.timerStart > 0;
        r.timerStopped = false;
      }
      return true; // the cursor stays on the button
    },
  };
  const vspeedFields = (): Field[] =>
    r.vspeeds.flatMap((v, i): Field[] => [
      { id: `v${i}`, inner: (d) => void (v.kt = Math.max(0, Math.min(999, v.kt + Math.sign(d)))) },
      { id: `o${i}`, inner: (d) => void (v.on = d > 0) },
    ]);
  const MINS = ["OFF", "BARO", "TEMP COMP"] as const;
  const minsField: Field = {
    id: "mins",
    inner(d) {
      const i = MINS.indexOf(r.minimumsSource);
      r.minimumsSource = MINS[Math.max(0, Math.min(MINS.length - 1, i + Math.sign(d)))];
      return true;
    },
  };
  const minsFtField: Field = { id: "minsFt", inner: (d) => void (r.minimumsFt = Math.max(0, Math.min(16000, r.minimumsFt + Math.sign(d) * 10))) };
  const tempField: Field = { id: "temp", inner: (d) => void (r.minimumsTempC = Math.max(-59, Math.min(59, r.minimumsTempC + Math.sign(d)))) };

  const fields = (): Field[] => {
    const f: Field[] = [timeField, dirField, btnField, ...vspeedFields(), minsField];
    if (r.minimumsSource !== "OFF") f.push(minsFtField);
    if (r.minimumsSource === "TEMP COMP") f.push(tempField);
    return f;
  };
  const cursor = new Cursor(fields);
  cursor.activate("time");
  const close = () => app.pfd.closeWindow();

  const win: PfdWindow = {
    id: "tmr",
    cursor: true,
    close() {
      edit = null;
      dirList = null;
    },
    handle(ev: GduEvent) {
      if (menu) {
        const res = menu.handle(ev);
        if (res === "close") menu = null;
        return res !== false;
      }
      if (ev.kind === "key") {
        if (ev.key === "FMS_PUSH") {
          // An open list or an edit is dropped with the window.
          close();
          return true;
        }
        if (ev.key === "MENU") {
          cursor.current()?.cancel?.();
          menu = new PageMenu([
            { label: "All References On", action: () => r.vspeeds.forEach((v) => (v.on = true)) },
            { label: "All References Off", action: () => r.vspeeds.forEach((v) => (v.on = false)) },
            {
              label: "Restore Defaults",
              action: () => {
                const d = factoryVspeeds();
                r.vspeeds.forEach((v, i) => {
                  v.kt = d[i].kt;
                  v.on = d[i].on;
                });
              },
            },
          ]);
          return true;
        }
      }
      // CLR with nothing to cancel falls through: the PFD closes the window.
      return cursor.handle(ev);
    },
    draw(ctx: Ctx) {
      if (menu) {
        menu.draw(ctx);
        return;
      }
      const body = drawPfdWindowFrame(ctx, "References");
      cursor.clamp();
      const cur = cursor.current()?.id ?? null;
      const L = body.x + 6;
      const grey = "#b4b8ba";
      // Timer row.
      let y = body.y + 16;
      txt(ctx, "Timer", L, y, grey, 19);
      {
        const digits = edit ?? hms(r.timerSeconds);
        const s2 = `${digits[0]}${digits[1]}:${digits[2]}${digits[3]}:${digits[4]}${digits[5]}`;
        const x0 = L + 66;
        const whole = cur === "time" && !edit;
        if (whole) {
          ctx.fillStyle = COL.cyan;
          ctx.fillRect(x0 - 3, y - 11, width(ctx, s2, 20) + 6, 22);
        }
        let x = x0;
        for (let i = 0, d = 0; i < s2.length; i++) {
          const ch = s2[i];
          const isDigit = ch !== ":";
          const w = width(ctx, ch, 20);
          // Editing: the digit under the cursor black on cyan, the others cyan.
          const at = !!edit && isDigit && d === editAt;
          if (at) {
            ctx.fillStyle = COL.cyan;
            ctx.fillRect(x - 1, y - 11, w + 2, 22);
          }
          txt(ctx, ch, x, y, whole || at ? "#000" : COL.cyan, 20);
          x += w;
          if (isDigit) d++;
        }
      }
      const dirX = L + 166;
      {
        const dir = down ? "Dn" : "Up";
        if (cur === "dir" && dirList === null) {
          ctx.fillStyle = COL.cyan;
          ctx.fillRect(dirX - 3, y - 11, width(ctx, dir, 20) + 6, 22);
        }
        txt(ctx, dir, dirX, y, cur === "dir" && dirList === null ? "#000" : COL.cyan, 20);
      }
      {
        const b = btnState();
        const bw = 70, bx = body.x + body.w - bw - 8;
        ctx.beginPath();
        ctx.roundRect(bx, y - 11, bw, 22, 10);
        if (cur === "btn") {
          ctx.fillStyle = COL.cyan;
          ctx.fill();
        }
        ctx.strokeStyle = COL.cyan;
        ctx.lineWidth = 1.5;
        ctx.stroke();
        txt(ctx, b, bx + bw / 2, y, cur === "btn" ? "#000" : COL.cyan, 19, "center");
      }
      const timerY = y;
      y += 16;
      line(ctx, body.x + 2, y, body.x + body.w - 2, y, "#6c7275", 1);
      // V-speed rows.
      y += 14;
      const factory = factoryVspeeds();
      r.vspeeds.forEach((v, i) => {
        txt(ctx, v.name, L, y, "#fff", 19);
        const changed = v.kt !== factory[i]?.kt;
        valueField(ctx, String(v.kt), "KT", L + 178, y, COL.cyan, cur === `v${i}`, 21);
        if (changed) txt(ctx, "*", L + 181, y - 2, "#fff", 16);
        optionField(ctx, v.on ? "On" : "Off", L + 240, y, COL.cyan, cur === `o${i}`, 19, v.on ? "left" : "right", COL.green);
        y += 22;
      });
      y -= 7;
      line(ctx, body.x + 2, y, body.x + body.w - 2, y, "#6c7275", 1);
      y += 16;
      // Minimums.
      txt(ctx, "MINS", L, y, grey, 19);
      optionField(ctx, r.minimumsSource === "OFF" ? "Off" : r.minimumsSource === "BARO" ? "BARO" : "TEMP COMP", L + 122, y, COL.cyan, cur === "mins", 19, r.minimumsSource === "OFF" ? "right" : r.minimumsSource === "BARO" ? "both" : "left", COL.green);
      if (r.minimumsSource === "OFF") valueField(ctx, "_____", "FT", body.x + body.w - 8, y, "#fff", false, 21);
      else valueField(ctx, String(r.minimumsFt), "FT", body.x + body.w - 8, y, COL.cyan, cur === "minsFt", 21);
      if (r.minimumsSource === "TEMP COMP") {
        y += 24;
        txt(ctx, "Temp At", L, y, grey, 18);
        txt(ctx, r.minimumsAirport || "____", L + 70, y, "#fff", 19);
        const t = r.minimumsTempC;
        valueField(ctx, `${t < 0 ? "−" : ""}${Math.abs(t)}°`, "C", L + 196, y, COL.cyan, cur === "temp", 21);
        const comp = tempCompensated(r.minimumsFt, r.minimumsAirportElevFt, r.minimumsTempC);
        valueField(ctx, String(comp), "FT", body.x + body.w - 26, y, "#fff", false, 19);
        snowflake(ctx, body.x + body.w - 14, y);
      }
      // The UP/DOWN list, open over the window below the field.
      if (dirList !== null) {
        const lx = dirX - 8, ly = timerY + 12, lw = 52, rh = 24;
        ctx.beginPath();
        ctx.roundRect(lx, ly, lw, rh * 2 + 8, 4);
        ctx.fillStyle = "#1b1f22";
        ctx.fill();
        ctx.strokeStyle = "#a4aaac";
        ctx.lineWidth = 1.5;
        ctx.stroke();
        ["Up", "Dn"].forEach((label, i) => {
          const yy = ly + 4 + i * rh + rh / 2;
          const sel = i === dirList;
          if (sel) {
            ctx.fillStyle = COL.cyan;
            ctx.fillRect(lx + 4, yy - rh / 2 + 1, lw - 8, rh - 2);
          }
          txt(ctx, label, lx + 9, yy, sel ? "#000" : COL.cyan, 20);
        });
      }
    },
  };
  return win;
}

function snowflake(ctx: Ctx, x: number, y: number) {
  for (let a = 0; a < 3; a++) {
    const t = (a * Math.PI) / 3;
    line(ctx, x - Math.cos(t) * 7, y - Math.sin(t) * 7, x + Math.cos(t) * 7, y + Math.sin(t) * 7, "#fff", 1.5);
  }
}
