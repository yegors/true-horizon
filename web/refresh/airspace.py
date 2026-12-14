"""Cut the airspace around the showcase's region out of the airspace store.

    python web/refresh/airspace.py <store root holding airspace/> <out file>

The page has no SD card: it gets the airspaces whose boxes touch the demonstration area, in the
store's own layout (firmware/panel/Airspace.h), so WebPanel.cpp reads it as the panel
reads airspace.bin. Records keep their order, south edge first.
"""
import os
import struct
import sys
import zlib

# The region.py area with the map's reach around it. All of it is south of the border.
SOUTH, NORTH, WEST, EAST = 45.9, 48.1, -123.6, -120.3
RECORD = struct.Struct("<6i2I2i3H2B4s")


def main():
    root, out = sys.argv[1], sys.argv[2]
    with open(os.path.join(root, "airspace", "airspace.bin"), "rb") as f:
        data = f.read()
    assert data[:4] == b"GNCA" and data[4] in (1, 2) and data[6] == RECORD.size, "not an airspace store"
    head = list(struct.unpack_from("<10I", data, 8))
    count, names_at, names_bytes, geometry_at, geometry_bytes = head[:5]
    # A sealed store is held to its checksum before anything is cut from it: a damaged one is not sealed again.
    if data[4] == 2:
        whole = zlib.crc32(data[geometry_at:geometry_at + geometry_bytes], zlib.crc32(data[64:names_at + names_bytes], zlib.crc32(data[:44])))
        assert whole == head[9], "the store's bytes do not give its checksum: damaged"
    box = [int(round(v * 1e6)) for v in (SOUTH, NORTH, WEST, EAST)]
    records, names, geometry, vertices = [], bytearray(), bytearray(), 0
    for i in range(count):
        r = list(RECORD.unpack_from(data, 64 + i * RECORD.size))
        south, west, north, east = r[:4]
        if north < box[0] or south > box[1] or east < box[2] or west > box[3]:
            continue
        # Its four strings.
        at = names_at + r[7]
        end = at
        for _ in range(4):
            end = data.index(b"\0", end) + 1
        # Its rings: a count, then that many latitude and longitude pairs.
        word = geometry_at + r[6]
        stop = word
        for _ in range(r[11]):
            n = struct.unpack_from("<i", data, stop)[0]
            stop += 4 + 8 * n
            vertices += n
        r[6], r[7] = len(geometry), len(names)
        names += data[at:end]
        geometry += data[word:stop]
        records.append(RECORD.pack(*r))
    names_at = 64 + len(records) * RECORD.size
    geometry_at = (names_at + len(names) + 3) & ~3
    head[:5] = [len(records), names_at, len(names), geometry_at, len(geometry)]
    head[7] = vertices
    body = b"".join(records) + bytes(names)
    # Sealed, as the store is (tools/airspace.py): version 2, with the checksum of the header before it and the parts kept.
    front = b"GNCA" + struct.pack("<HH", 2, RECORD.size) + struct.pack("<9I", *head[:9])
    head[9] = zlib.crc32(bytes(geometry), zlib.crc32(body, zlib.crc32(front)))
    body += b"\0" * (geometry_at - 64 - len(body)) + bytes(geometry)
    with open(out, "wb") as f:
        f.write(front + struct.pack("<I", head[9]) + data[48:64] + body)
    print(f"{len(records)} airspaces, {vertices} vertices, {os.path.getsize(out) / 1e3:.0f} kB")


if __name__ == "__main__":
    main()
