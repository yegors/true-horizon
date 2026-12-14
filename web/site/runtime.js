// The panel's firmware in WebAssembly (panel.wasm, built from web/WebPanel.cpp by web/build.py),
// started the same way by the showcase (index.html), the bench (bench/index.html), the stills
// (web/refresh/stills.js) and the smoke test (web/smoke.js). Only this file speaks WASI to the program,
// so the four cannot drift apart.
//
//   const run = await TrueHorizon.start(bytes, { files, log });
//   run.panel       the program's exports (start, tick, touch, set, get, ...)
//   run.pixels()    the frame, 800 x 480 RGBA, as a view into the program's memory
//   run.hand(bytes, panel.regionBuffer, panel.regionReady)   copy a file into the program and announce it
//   run.text(n)     a string the program holds (panel.text)
//   run.files       the panel's SD card: { "approach/approaches.bin": Uint8Array, ... }, read through WASI
//   run.missing     WASI calls the program imports that this file does not provide (each answers ENOSYS)
(function (root) {
  "use strict";
  const W = 800, H = 480;
  const EBADF = 8, ENOENT = 44, ENOSYS = 52, ESPIPE = 70;

  // The panel's card: files under /sdcard (preopened as descriptor 3), read as the firmware reads them.
  function card(memory, files) {
    const open = new Map();
    let next = 4;
    const view = () => new DataView(memory().buffer), bytes = () => new Uint8Array(memory().buffer);
    return {
      fd_prestat_get(fd, at) {
        if (fd !== 3) return EBADF;
        view().setUint32(at, 0, true);
        view().setUint32(at + 4, 7, true);
        return 0;
      },
      fd_prestat_dir_name(fd, at, length) {
        if (fd !== 3) return EBADF;
        bytes().set(new TextEncoder().encode("/sdcard").subarray(0, length), at);
        return 0;
      },
      fd_fdstat_get(fd, at) {
        if (fd !== 3 && !open.has(fd)) return EBADF;
        const v = view();
        v.setBigUint64(at, BigInt(fd === 3 ? 3 : 4), true);  // A directory, or a file; no flags.
        v.setBigUint64(at + 8, 0xffffffffffffffffn, true);
        v.setBigUint64(at + 16, 0xffffffffffffffffn, true);
        return 0;
      },
      fd_fdstat_set_flags: () => 0,
      path_open(folder, lookup, nameAt, nameLength, how, rights, inherited, flags, fdAt) {
        const data = folder === 3 && files[new TextDecoder().decode(bytes().slice(nameAt, nameAt + nameLength))];
        if (!data) return ENOENT;
        open.set(next, { data, at: 0 });
        view().setUint32(fdAt, next++, true);
        return 0;
      },
      // stat(): the phone link asks it of a file before it sends one to the app. Only the size is told.
      path_filestat_get(folder, lookup, nameAt, nameLength, at) {
        const data = folder === 3 && files[new TextDecoder().decode(bytes().slice(nameAt, nameAt + nameLength))];
        if (!data) return ENOENT;
        bytes().fill(0, at, at + 64);
        view().setUint8(at + 16, 4);  // A regular file.
        view().setBigUint64(at + 24, 1n, true);
        view().setBigUint64(at + 32, BigInt(data.length), true);
        return 0;
      },
      fd_read(fd, vectors, count, readAt) {
        const f = open.get(fd);
        if (!f) return EBADF;
        let total = 0;
        for (let i = 0; i < count; i++) {
          const to = view().getUint32(vectors + 8 * i, true), room = view().getUint32(vectors + 8 * i + 4, true);
          const n = Math.min(room, f.data.length - f.at);
          bytes().set(f.data.subarray(f.at, f.at + n), to);
          f.at += n;
          total += n;
          if (n < room) break;
        }
        view().setUint32(readAt, total, true);
        return 0;
      },
      fd_seek(fd, offset, whence, at) {
        const f = open.get(fd);
        if (!f) return ESPIPE;
        const from = whence === 0 ? 0 : whence === 1 ? f.at : f.data.length;
        f.at = Math.min(f.data.length, Math.max(0, from + Number(offset)));
        view().setBigUint64(at, BigInt(f.at), true);
        return 0;
      },
      fd_close(fd) {
        open.delete(fd);
        return 0;
      },
    };
  }

  // What the program prints (the panel's serial lines) goes to log, a line at a time; null drops it.
  function output(memory, log) {
    let pending = "";
    const decoder = new TextDecoder();
    return {
      fd_write(fd, vectors, count, written) {
        const view = new DataView(memory().buffer);
        let total = 0;
        for (let i = 0; i < count; i++) {
          const base = view.getUint32(vectors + 8 * i, true), length = view.getUint32(vectors + 8 * i + 4, true);
          if (log) pending += decoder.decode(new Uint8Array(memory().buffer, base, length));
          total += length;
        }
        view.setUint32(written, total, true);
        if (log) {
          const lines = pending.split("\n");
          pending = lines.pop();
          for (const line of lines) log(line);
        }
        return 0;
      },
    };
  }

  async function start(program, { files = {}, log = null } = {}) {
    let memory;
    const mem = () => memory;
    const wasi = {
      ...card(mem, files),
      ...output(mem, log),
      environ_sizes_get: () => 0,
      environ_get: () => 0,
      clock_time_get: () => 0,
      proc_exit: () => {},
    };
    const module = await WebAssembly.compile(program);
    // A call the program imports that is not above would stop it loading at all (a blank page):
    // answer it with ENOSYS instead, and list it, so the smoke test fails and the page still runs.
    const missing = [];
    for (const { module: from, name, kind } of WebAssembly.Module.imports(module)) {
      if (from === "wasi_snapshot_preview1" && kind === "function" && !(name in wasi)) {
        missing.push(name);
        wasi[name] = () => ENOSYS;
      }
    }
    if (missing.length) console.warn("runtime.js does not provide WASI " + missing.join(", "));
    const instance = await WebAssembly.instantiate(module, { wasi_snapshot_preview1: wasi });
    const panel = instance.exports;
    memory = panel.memory;
    panel._initialize();
    return {
      panel, files, missing,
      get memory() { return memory; },
      pixels: () => new Uint8ClampedArray(memory.buffer, panel.pixels(), W * H * 4),
      hand(bytes, buffer, ready) {
        const at = buffer(bytes.length);  // First: it may grow the memory, which replaces memory.buffer.
        new Uint8Array(memory.buffer, at, bytes.length).set(bytes);
        return ready();
      },
      text(n) {
        const m = new Uint8Array(memory.buffer);
        const at = panel.text(n);
        let end = at;
        while (m[end]) end++;
        return new TextDecoder().decode(m.subarray(at, end));
      },
    };
  }

  const api = { W, H, start };
  if (typeof module === "object" && module.exports) module.exports = api;
  else root.TrueHorizon = api;
})(typeof self !== "undefined" ? self : this);
