"""Cut a region out of the terrain store for the showcase page's simulator.

    python web/refresh/region.py <store root holding terrain/> <out file> [south north west east]

The page has no SD card: it gets one gzip file holding every chunk of every level that covers
the demonstration area (finer levels over a smaller box), plus the runways and obstacles in
reach. WebPanel.cpp reads it (terrainReady). Layout, little-endian:

    "GNCW" u32 version 1, u32 levels
    per level: i32 firstRow, firstCol, rows, cols          (chunk units)
    per level: rows*cols i32, the chunk's index, or -1 where the store has none (water)
    u32 chunks, then each chunk: 256*256 i16, less the planar prediction
                                            h[r][c-1] + h[r-1][c] - h[r-1][c-1] (smaller zipped)
    u32 runways, 32-byte runways            (as terrain/runways.bin)
    u32 obstacles, 12-byte obstacles        (as terrain/obstacles.bin)

Outside a level's box the page builds that level's chunks from the level above.
"""
import gzip
import math
import os
import struct
import sys

import numpy as np

BASE = 3.0  # Arc-seconds between level 0 samples.
LEVELS = 8
SIDE = 256

# The demonstration area: Puget Sound, Seattle, the Cascades and Mount Rainier. Degrees of
# margin around it, per level: the finest levels only where the aircraft flies low.
SOUTH, NORTH, WEST, EAST = 46.74, 47.70, -122.46, -121.36
# A level k window reaches about 16 * 92 m * 2^k each way from the aircraft: the margins are that,
# rounded up. Level 0 covers less than the area: beyond it the page builds it from level 1.
MARGIN = [-0.06, 0.04, 0.08, 0.14, 0.24, 0.45, 0.9, 1.7]


def chunk_box(level, south, north, west, east):
    per = 3600 / (BASE * (1 << level))
    r0 = int(math.floor((90 - north) * per)) >> 8
    r1 = int(math.floor((90 - south) * per)) >> 8
    c0 = int(math.floor((west + 180) * per)) >> 8
    c1 = int(math.floor((east + 180) * per)) >> 8
    return r0, c0, r1 - r0 + 1, c1 - c0 + 1


def read_row(root, level, row):
    path = os.path.join(root, "terrain", str(level), f"{row}.pk")
    if not os.path.exists(path):
        return None
    with open(path, "rb") as f:
        data = f.read()
    assert data[:4] == b"GNCT", path
    first, count = struct.unpack_from("<II", data, 12)
    offsets = struct.unpack_from(f"<{count}I", data, 32)
    return data, first, offsets


def main():
    root, out = sys.argv[1], sys.argv[2]
    if len(sys.argv) == 7:  # Another place, for the page's stills (stills.js).
        global SOUTH, NORTH, WEST, EAST
        SOUTH, NORTH, WEST, EAST = map(float, sys.argv[3:7])
    head = bytearray(b"GNCW" + struct.pack("<II", 1, LEVELS))
    tables, chunks = [], []
    for k in range(LEVELS):
        m = MARGIN[k]
        r0, c0, rows, cols = chunk_box(k, SOUTH - m, NORTH + m, WEST - m * 1.5, EAST + m * 1.5)
        head += struct.pack("<iiii", r0, c0, rows, cols)
        table = []
        for r in range(r0, r0 + rows):
            got = read_row(root, k, r)
            for c in range(c0, c0 + cols):
                index = -1
                if got:
                    data, first, offsets = got
                    if first <= c < first + len(offsets) and offsets[c - first]:
                        at = offsets[c - first]
                        h = np.frombuffer(data, "<i2", SIDE * SIDE, at).reshape(SIDE, SIDE)
                        h = h.astype(np.int32)
                        p = np.zeros_like(h)
                        p[0, 1:] = h[0, :-1]
                        p[1:, 0] = h[:-1, 0]
                        p[1:, 1:] = h[1:, :-1] + h[:-1, 1:] - h[:-1, :-1]
                        d = h - p
                        index = len(chunks)
                        chunks.append(d.astype("<i2").tobytes())
                table.append(index)
        tables.append(table)
        print(f"level {k}: rows {r0}+{rows} cols {c0}+{cols}, {sum(i >= 0 for i in table)} land chunks")
    body = bytearray(head)
    for t in tables:
        body += struct.pack(f"<{len(t)}i", *t)
    body += struct.pack("<I", len(chunks))
    for c in chunks:
        body += c

    # Runways and obstacles within reach of the area, in the store's order (by latitude).
    reach = 1.2
    def within(lat, lon):
        return SOUTH - reach <= lat <= NORTH + reach and WEST - reach * 1.5 <= lon <= EAST + reach * 1.5
    for name, magic, size in (("runways", b"GNCR", 32), ("obstacles", b"GNCO", 12)):
        with open(os.path.join(root, "terrain", name + ".bin"), "rb") as f:
            data = f.read()
        assert data[:4] == magic
        (count,) = struct.unpack_from("<I", data, 8)
        kept = []
        for i in range(count):
            rec = data[16 + i * size: 16 + (i + 1) * size]
            # A runway holds both ends' latitudes, then both longitudes.
            lat, lon = struct.unpack_from("<f", rec, 0)[0], struct.unpack_from("<f", rec, 8 if size == 32 else 4)[0]
            if within(lat, lon):
                kept.append(rec)
        body += struct.pack("<I", len(kept)) + b"".join(kept)
        print(f"{name}: {len(kept)}")
    packed = gzip.compress(bytes(body), 9)
    with open(out, "wb") as f:
        f.write(packed)
    print(f"{len(chunks)} chunks, {len(body) / 1e6:.1f} MB raw, {len(packed) / 1e6:.2f} MB zipped -> {out}")


if __name__ == "__main__":
    main()
