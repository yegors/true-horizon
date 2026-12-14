// Reads a blackbox log (ArduPilot DataFlash, firmware/panel/Blackbox.h) into columns.
// The file names its own record types, fields and units, so nothing here knows the panel:
// the same rules as tools/blackbox.py's Reader, which the checks hold to the firmware.

const HEAD0 = 0xa3, HEAD1 = 0x95, FMT_TYPE = 128, FMT_LENGTH = 89;

// Field code: [bytes, kind, scale]. Kinds: a number read by DataView, or text of that many bytes.
const CODES = {
  b: [1, "i8", 1], B: [1, "u8", 1], M: [1, "u8", 1], h: [2, "i16", 1], H: [2, "u16", 1],
  i: [4, "i32", 1], I: [4, "u32", 1], f: [4, "f32", 1], d: [8, "f64", 1],
  c: [2, "i16", 0.01], C: [2, "u16", 0.01], e: [4, "i32", 0.01], E: [4, "u32", 0.01], L: [4, "i32", 1e-7],
  q: [8, "i64", 1], Q: [8, "u64", 1], n: [4, "text", 1], N: [16, "text", 1], Z: [64, "text", 1],
};

function text(bytes, at, length) {
  let end = at;
  while (end < at + length && bytes[end] !== 0) end++;
  return new TextDecoder("utf-8").decode(bytes.subarray(at, end));
}

function describe(bytes, at) {
  const type = bytes[at], length = bytes[at + 1];
  const name = text(bytes, at + 2, 4), format = text(bytes, at + 6, 16), labels = text(bytes, at + 22, 64);
  const fields = [];
  let offset = 0;
  const names = labels ? labels.split(",") : [];
  for (let i = 0; i < format.length; i++) {
    const code = CODES[format[i]];
    if (!code) return null;
    fields.push({ name: names[i], code: format[i], offset, bytes: code[0], kind: code[1], scale: code[2], unit: "" });
    offset += code[0];
  }
  if (offset + 3 !== length || names.length !== format.length) return null;
  return { type, length, name, format, fields, count: 0 };
}

// Walks the records, calling visit(format, offset of the payload) for each. Bytes that are no record are skipped
// and counted, as the Python reader does.
function walk(bytes, formats, visit) {
  const n = bytes.length;
  let i = 0, skipped = 0;
  while (i + 3 <= n) {
    if (bytes[i] !== HEAD0 || bytes[i + 1] !== HEAD1) { i++; skipped++; continue; }
    const t = bytes[i + 2];
    if (t === FMT_TYPE) {
      if (i + FMT_LENGTH > n) break;
      const f = describe(bytes, i + 3);
      if (f && !formats[f.type]) formats[f.type] = f;
      i += FMT_LENGTH;
      continue;
    }
    const f = formats[t];
    if (!f) { i++; skipped++; continue; }
    if (i + f.length > n) break;
    visit(f, i + 3);
    i += f.length;
  }
  return skipped;
}

/** Parses a log. Returns { types: { NAME: { count, fields: [{name, unit, text}], cols: { field: array } } }, skipped }.
 *  Numbers are Float64Array columns; TimeUS becomes `t`, seconds since the panel started. Text is an array. */
export function parse(buffer) {
  const bytes = new Uint8Array(buffer);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const formats = {};
  walk(bytes, formats, (f) => { f.count++; });
  const types = {};
  for (const f of Object.values(formats)) {
    const cols = {};
    for (const field of f.fields) {
      cols[field.name] = field.kind === "text" ? new Array(f.count) : new Float64Array(f.count);
    }
    f.cols = cols;
    f.row = 0;
  }
  const again = {};
  for (const f of Object.values(formats)) again[f.type] = f;
  const skipped = walk(bytes, again, (f, at) => {
    const row = f.row++;
    for (const field of f.fields) {
      const p = at + field.offset;
      let v;
      switch (field.kind) {
        case "u8": v = bytes[p]; break;
        case "i8": v = view.getInt8(p); break;
        case "u16": v = view.getUint16(p, true); break;
        case "i16": v = view.getInt16(p, true); break;
        case "u32": v = view.getUint32(p, true); break;
        case "i32": v = view.getInt32(p, true); break;
        case "f32": v = view.getFloat32(p, true); break;
        case "f64": v = view.getFloat64(p, true); break;
        case "u64": v = Number(view.getBigUint64(p, true)); break;
        case "i64": v = Number(view.getBigInt64(p, true)); break;
        default: f.cols[field.name][row] = text(bytes, p, field.bytes); continue;
      }
      f.cols[field.name][row] = field.scale === 1 ? v : v * field.scale;
    }
  });
  // Units: UNIT names each unit by a letter, FMTU gives a record type's letters in field order.
  const units = {};
  const unit = Object.values(formats).find((f) => f.name === "UNIT");
  if (unit) for (let r = 0; r < unit.count; r++) units[String.fromCharCode(unit.cols.Id[r] & 255)] = unit.cols.Label[r];
  const fmtu = Object.values(formats).find((f) => f.name === "FMTU");
  if (fmtu) {
    for (let r = 0; r < fmtu.count; r++) {
      const target = formats[fmtu.cols.FmtType[r]];
      if (!target) continue;
      const ids = fmtu.cols.UnitIds[r];
      target.fields.forEach((field, i) => { field.unit = units[ids[i]] || ""; });
    }
  }
  for (const f of Object.values(formats)) {
    if (f.cols.TimeUS) {
      const t = f.cols.TimeUS;
      for (let r = 0; r < t.length; r++) t[r] /= 1e6;
      f.cols.t = t;
    }
    types[f.name] = {
      count: f.count,
      fields: f.fields.filter((x) => x.name !== "TimeUS").map((x) => ({
        name: x.name, unit: x.name === "TimeUS" ? "s" : x.unit, text: x.kind === "text",
      })),
      cols: f.cols,
    };
  }
  return { types, skipped, bytes: bytes.length };
}
