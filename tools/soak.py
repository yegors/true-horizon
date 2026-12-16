#!/usr/bin/env python3
"""Start the panel over and over on the bench and count the starts it does not survive.

    python tools/soak.py <port> [--starts 50] [--seconds 180] [--out .private/soak/<name>] [--send "<text>@<s>"]...

The resets this looks for come in the first minutes after a start, so many short runs find them sooner than
one long one. Each start pulls the board's reset line through its USB serial adapter, then listens. A restart
nobody asked for ends that start, and its time and everything printed around it are kept. The chip's ROM
prints a line at every start, which is how one is seen.

--rest holds the panel in reset before each start, so that it starts cool, as after a night off.
--send types text at the panel a number of seconds into each start, to drive what is suspected.

Run it with a Python that can open the port (on WSL, Windows' own: python.exe). Needs pyserial. It writes
only into --out, which must be an ignored folder: what the panel prints has positions in it.
"""
import argparse
import json
import os
import re
import sys
import time

BANNER = re.compile(rb"rst:0x[0-9a-f]+ \(([^)]*)\)|ESP-ROM:")
# The lines that say why, printed by the start after.
WHY = re.compile(r"PANEL BBOX (start reason|previous session|the loop was|crash in)|PANEL TICK|PANEL CLOCKS?|Guru|panic|abort\(\)")


def wilson(bad, n, z=1.96):
    """The 95 % interval of a rate: 0 of 20 is not 'never'."""
    if not n:
        return 0.0, 1.0
    p = bad / n
    mid, half = p + z * z / (2 * n), z * ((p * (1 - p) + z * z / (4 * n)) / n) ** 0.5
    return max(0.0, (mid - half) / (1 + z * z / n)), min(1.0, (mid + half) / (1 + z * z / n))


def pulse(port, held=0.12):
    port.dtr = False
    port.rts = True
    time.sleep(held)
    port.reset_input_buffer()
    port.rts = False


class PortLost(Exception):
    """The board's USB adapter left the bus: the cable, the hub or its power, not the panel's program."""


def reopen(port, wait=60):
    """Close the port and open it again once it is back. False: it did not come back."""
    for _ in range(wait):
        try:
            port.close()
            port.open()
            return True
        except Exception:
            time.sleep(1)
    return False


def one_start(port, seconds, sends, rest=0.12, grace=3.0, after=14.0):
    """One start: (seconds it ran, what it printed, restarted by itself)."""
    try:
        return listen(port, seconds, sends, rest, grace, after)
    except OSError as e:  # pyserial's own error is one.
        raise PortLost(str(e))


def listen(port, seconds, sends, rest, grace, after):
    pulse(port, rest)
    began = time.monotonic()
    heard = bytearray()
    sends = sorted(sends)
    restarted = None
    while True:
        t = time.monotonic() - began
        if restarted is None and t >= seconds:
            break
        if restarted is not None and t >= restarted + after:
            break
        while sends and t >= sends[0][0] and restarted is None:
            port.write(sends.pop(0)[1].encode())
        got = port.read(4096)
        if not got:
            continue
        seen = max(0, len(heard) - 64)
        heard += got
        # The reset we asked for prints a banner of its own in the first moments.
        if restarted is None and t > grace and BANNER.search(heard, seen):
            restarted = t
    return restarted if restarted is not None else seconds, bytes(heard), restarted is not None


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("port")
    p.add_argument("--starts", type=int, default=50)
    p.add_argument("--seconds", type=float, default=180)
    p.add_argument("--out", default=".private/soak/run")
    p.add_argument("--send", action="append", default=[], metavar="TEXT@S")
    p.add_argument("--rest", type=float, default=0, metavar="S", help="hold the panel in reset this long before each start, to cool")
    p.add_argument("--stop-after", type=int, default=0, metavar="N", help="stop once N starts have failed")
    args = p.parse_args()
    sends = []
    for s in args.send:
        text, _, at = s.rpartition("@")
        sends.append((float(at), text.replace("\\n", "\n")))
    import serial  # Here, so --help works without it.
    os.makedirs(args.out, exist_ok=True)
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = args.port, 115200, 0.2
    port.dtr = port.rts = False
    port.open()
    bad, done, lost, caught = 0, 0, 0, 0
    with open(os.path.join(args.out, "starts.jsonl"), "a", encoding="utf-8") as log:
        for i in range(1, args.starts + 1):
            try:
                ran, heard, failed = one_start(port, args.seconds, list(sends), max(0.12, args.rest))
            except PortLost as e:
                lost += 1
                log.write(json.dumps({"start": i, "port_lost": time.strftime("%H:%M:%S"), "why": str(e)[:200]}) + "\n")
                log.flush()
                print(f"start {i}: the USB port was lost ({lost} times): the cable, the hub or its power. Not counted.", flush=True)
                if not reopen(port):
                    print("It did not come back.", flush=True)
                    return 2
                continue
            text = heard.decode("utf-8", "replace").replace("\r", "")
            done += 1
            bad += failed
            build = re.search(r"PANEL BUILD .*?commit=(\S+)", text)
            row = {"start": i, "ran_s": round(ran, 1), "restarted": failed, "build": build.group(1) if build else None}
            # A clock that jumped and was put right, or a tick brought back (TickWatch.h): no restart, and the thing
            # looked for all the same.
            ticks = [x.strip()[:400] for x in text.split("\n") if re.search(r"PANEL (TICK|CLOCK) ", x) and "session before" not in x]
            if ticks:
                row["tick"] = ticks[:8]
                caught += 1
            warm = re.search(r"cabin=(-?[0-9.]+)", text)
            if warm:
                row["cabin_c"] = float(warm.group(1))
            if failed or ticks or i == 1:
                name = f"start-{time.strftime('%H%M%S')}.txt"
                with open(os.path.join(args.out, name), "w", encoding="utf-8") as f:
                    f.write(text)
                row["log"] = name
            if failed:
                cut = text.rfind("rst:0x")
                row["why"] = [x.strip()[:400] for x in text[max(0, cut):].split("\n") if WHY.search(x)]
            log.write(json.dumps(row) + "\n")
            log.flush()
            lo, hi = wilson(bad, done)
            print(f"start {i}: " + (f"RESTARTED at {ran:.1f} s" if failed else f"ran {ran:.0f} s")
                  + (", A CLOCK WENT WRONG and was put right" if ticks else "")
                  + f"   {bad} of {done} failed ({100 * lo:.0f} to {100 * hi:.0f} %), {caught} caught", flush=True)
            if args.stop_after and bad >= args.stop_after:
                break
    port.close()
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
