"""Grid router for the sensor pod board. Called from make_board.py inside KiCad's Python.

Stack: F.Cu parts and signals, In1.Cu ground plane, In2.Cu 3.3 V plane, B.Cu signals and ground pour.
Every ground and 3.3 V pad gets a short stub to a via into its plane. The other nets are routed on a
0.1 mm grid with 45 degree moves, on the two outer layers, power nets first and widest. KiCad's own
design-rule check is run on the result afterwards; this file only has to produce copper that passes it.
"""
from __future__ import annotations

import collections
import heapq
import math
import time

import numpy as np
import pcbnew
from pcbnew import FromMM

G = 0.1  # grid pitch, mm
CLR = 0.17  # spacing the router keeps between copper of different nets; the board rule is 0.15
EDGE = 0.4  # copper to board edge
VIA_D, VIA_H = 0.6, 0.3
WIDTH = {"s": 0.15, "e": 0.25, "p": 0.5}
RAD = {"s": WIDTH["s"] / 2 + CLR, "e": WIDTH["e"] / 2 + CLR, "p": WIDTH["p"] / 2 + CLR, "v": VIA_D / 2 + CLR}
VIA_COST = 25.0  # in grid steps
SOFT = 6.0  # extra cost per grid step through copper that would have to be ripped up
HIST = 3.0  # added to a cell each time something was ripped up to get through it
HEAVY = 30.0  # extra cost per step through the copper of a power net
FALLBACK = {"p": ("p", "e"), "e": ("e", "s"), "s": ("s",)}
PLANES = ("GND", "3V3")
POWER = ("BB_L1", "BB_L2", "SW5", "VBUS", "VGEN", "VBAT", "VCELL", "5V", "V_LSR", "PH_A", "PH_B", "PH_C")  # routed first, 0.5 mm
MEDIUM = ("3V3_A", "VINA", "MAG_C1")  # 0.25 mm
SQ2 = math.sqrt(2.0)
INF = float("inf")


class Router:
    def __init__(self, geo, log=print):
        self.geo, self.log = geo, log
        self.W, self.H = geo["w"], geo["h"]
        self.nx = int(round(self.W / G)) + 1
        self.ny = int(round(self.H / G)) + 1
        self.N = self.nx * self.ny
        self.xs = np.arange(self.nx) * G
        self.ys = np.arange(self.ny) * G
        self.own = {c: np.zeros((2, self.ny, self.nx), np.int32) for c in RAD}
        self.viablock = np.zeros((self.ny, self.nx), bool)
        names = sorted({p["net"] for p in geo["pads"] if p["net"]})
        self.netid = {n: i + 1 for i, n in enumerate(names)}
        self.netname = {i: n for n, i in self.netid.items()}
        self.pads = geo["pads"]
        for k, p in enumerate(self.pads):
            p["id"] = self.netid.get(p["net"], 0)
            p["idx"] = k
        self.tracks, self.vias = [], []  # (net, layer, x1, y1, x2, y2, w, unit), (net, x, y, unit)
        self.net_vias = {}  # net id -> set of grid cells (j * nx + i) holding a via or plated hole of that net
        self.failed = []
        self.unit = None  # what the copper being added belongs to: a net name, or ("fan", pad index)
        self.protected = set()  # units that have been ripped up often enough
        self.ripped = []
        self.why = {}  # net name -> pins that could not be reached
        self.hist = np.zeros((2, self.ny, self.nx), np.float32)  # where routes keep fighting over the same cells
        self._static()
        self.base = self.snapshot()  # the board with pads only

    # ------------------------------------------------------------ occupancy
    def _window(self, x0, y0, x1, y1, R):
        i0 = max(0, int(math.floor((x0 - R) / G)))
        i1 = min(self.nx - 1, int(math.ceil((x1 + R) / G)))
        j0 = max(0, int(math.floor((y0 - R) / G)))
        j1 = min(self.ny - 1, int(math.ceil((y1 + R) / G)))
        return slice(j0, j1 + 1), slice(i0, i1 + 1)

    def _put(self, c, layers, net, js, is_, mask):
        for L in layers:
            a = self.own[c][L, js, is_]
            conflict = mask & (a != 0) & (a != net)
            free = mask & (a == 0)
            a[free] = net
            a[conflict] = -1

    def mark(self, layers, net, bbox, dist, classes=None, radius=None):
        """Claim every cell closer than the class radius to a piece of copper. radius overrides the radii."""
        for c in (classes or RAD):
            R = RAD[c] if radius is None else radius[c]
            js, is_ = self._window(*bbox, R)
            X = self.xs[is_][None, :]
            Y = self.ys[js][:, None]
            self._put(c, layers, net, js, is_, dist(X, Y) <= R + 1e-9)

    @staticmethod
    def d_rect(cx, cy, w, h, ang=0.0, rr=0.0):
        ca, sa = math.cos(math.radians(ang)), math.sin(math.radians(ang))

        def f(X, Y):
            u = (X - cx) * ca - (Y - cy) * sa
            v = (X - cx) * sa + (Y - cy) * ca
            return np.hypot(np.maximum(np.abs(u) - (w / 2 - rr), 0), np.maximum(np.abs(v) - (h / 2 - rr), 0)) - rr
        return f

    @staticmethod
    def d_seg(x1, y1, x2, y2, r):
        dx, dy = x2 - x1, y2 - y1
        L2 = dx * dx + dy * dy

        def f(X, Y):
            if L2 == 0:
                return np.hypot(X - x1, Y - y1) - r
            t = np.clip(((X - x1) * dx + (Y - y1) * dy) / L2, 0, 1)
            return np.hypot(X - (x1 + t * dx), Y - (y1 + t * dy)) - r
        return f

    def _static(self):
        g = self.geo
        X, Y = self.xs[None, :], self.ys[:, None]
        rc = g["corner"]
        qx = np.abs(X - self.W / 2) - (self.W / 2 - rc)
        qy = np.abs(Y - self.H / 2) - (self.H / 2 - rc)
        d_board = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - rc
        nx0, ny0, nx1, ny1 = g["notch"]
        qx = np.abs(X - (nx0 + nx1) / 2) - (nx1 - nx0) / 2
        qy = np.abs(Y - (ny0 + ny1) / 2) - (ny1 - ny0) / 2
        d_notch = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0)
        half = {c: RAD[c] - CLR for c in RAD}  # half width of the thing being routed
        for c in RAD:
            m = EDGE + half[c]
            self.own[c][:, (d_board > -m) | (d_notch < m)] = -1
        self.viablock |= (d_board > -(EDGE + VIA_D / 2)) | (d_notch < EDGE + VIA_D / 2)
        for (x0, y0, x1, y1) in g["keepouts"]:
            self.mark((0, 1), -1, (x0, y0, x1, y1), self.d_rect((x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y1 - y0), radius=half)
        for (x0, y0, x1, y1) in g.get("top_keepouts", []):
            self.mark((0,), -1, (x0, y0, x1, y1), self.d_rect((x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y1 - y0), radius=half)
        for h in g["holes"]:
            keep = 2.5 if h["d"] >= 2.0 else h["d"] / 2 + 0.3  # screw heads and posts around the M2 holes
            self.mark((0, 1), -1, (h["x"] - keep, h["y"] - keep, h["x"] + keep, h["y"] + keep),
                      self.d_seg(h["x"], h["y"], h["x"], h["y"], keep), radius=half)
            self._viablock(h["x"], h["y"], keep + VIA_D / 2)
        for p in self.pads:
            bb = self._pad_bbox(p)
            d = self._pad_dist(p)
            layers = (0, 1) if p["th"] else tuple(p["layers"])
            self.mark(layers, p["id"] or -1, bb, d)
            if p["th"]:
                self._viablock(p["x"], p["y"], p["drill"] / 2 + VIA_H / 2 + 0.3)
                if p["id"]:
                    self.net_vias.setdefault(p["id"], set()).add(self._cell(p["x"], p["y"]))
            else:  # no via in or against a surface pad
                self.mark(layers, -1, bb, d, classes=("v",), radius={"v": VIA_D / 2 + 0.05})

    def _pad_bbox(self, p):
        a = p["ang"] % 180
        w, h = (p["w"], p["h"]) if abs(a) < 1 else (p["h"], p["w"])
        return (p["x"] - w / 2, p["y"] - h / 2, p["x"] + w / 2, p["y"] + h / 2)

    def _pad_dist(self, p, shrink=0.0):
        w, h = p["w"] - 2 * shrink, p["h"] - 2 * shrink
        rr = min(w, h) / 2 if p["round"] else 0.0
        return self.d_rect(p["x"], p["y"], w, h, p["ang"], rr)

    def _cell(self, x, y):
        return int(round(y / G)) * self.nx + int(round(x / G))

    def _viablock(self, x, y, R):
        js, is_ = self._window(x, y, x, y, R)
        Xw, Yw = self.xs[is_][None, :], self.ys[js][:, None]
        self.viablock[js, is_] |= np.hypot(Xw - x, Yw - y) <= R

    def snapshot(self):
        return ({c: a.copy() for c, a in self.own.items()}, self.viablock.copy(), list(self.tracks), list(self.vias),
                {k: set(v) for k, v in self.net_vias.items()})

    def restore(self, snap):
        own, vb, tr, vi, nv = snap
        self.own = {c: a.copy() for c, a in own.items()}
        self.viablock = vb.copy()
        self.tracks, self.vias = list(tr), list(vi)
        self.net_vias = {k: set(v) for k, v in nv.items()}
        self.failed = []
        self.protected = set()

    # ------------------------------------------------------------ adding and removing copper
    def _mark_track(self, t):
        net, layer, x1, y1, x2, y2, w, _ = t
        self.mark((layer,), net, (min(x1, x2) - w / 2, min(y1, y2) - w / 2, max(x1, x2) + w / 2, max(y1, y2) + w / 2),
                  self.d_seg(x1, y1, x2, y2, w / 2))

    def _mark_via(self, v):
        net, x, y, _ = v
        r = VIA_D / 2
        self.mark((0, 1), net, (x - r, y - r, x + r, y + r), self.d_seg(x, y, x, y, r))
        self._viablock(x, y, VIA_D + 0.1)
        self.net_vias.setdefault(net, set()).add(self._cell(x, y))

    def add_seg(self, net, layer, x1, y1, x2, y2, w):
        if (x1, y1) != (x2, y2):
            self.tracks.append((net, layer, x1, y1, x2, y2, w, self.unit))
            self._mark_track(self.tracks[-1])

    def add_track(self, net, layer, pts, c):
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            self.add_seg(net, layer, x1, y1, x2, y2, WIDTH[c])

    def add_via(self, net, i, j):
        self.vias.append((net, i * G, j * G, self.unit))
        self._mark_via(self.vias[-1])

    def rip(self, units):
        """Take the copper of these units off the board."""
        units = set(units)
        nt = [t for t in self.tracks if t[7] not in units]
        nv = [v for v in self.vias if v[3] not in units]
        if len(nt) == len(self.tracks) and len(nv) == len(self.vias):
            return False
        own, vb, _, _, netv = self.base
        self.own = {c: a.copy() for c, a in own.items()}
        self.viablock = vb.copy()
        self.net_vias = {k: set(v) for k, v in netv.items()}
        self.tracks, self.vias = nt, nv
        for t in nt:
            self._mark_track(t)
        for v in nv:
            self._mark_via(v)
        return True

    def _occupied_by(self, units, c):
        """Cells a class c track may not use because of the copper of these units."""
        occ = np.zeros((2, self.ny, self.nx), bool)
        R = RAD[c]
        for (net, L, x1, y1, x2, y2, w, u) in self.tracks:
            if u in units:
                js, is_ = self._window(min(x1, x2) - w / 2, min(y1, y2) - w / 2, max(x1, x2) + w / 2, max(y1, y2) + w / 2, R)
                occ[L, js, is_] |= self.d_seg(x1, y1, x2, y2, w / 2)(self.xs[is_][None, :], self.ys[js][:, None]) <= R + 1e-9
        for (net, x, y, u) in self.vias:
            if u in units:
                r = VIA_D / 2
                js, is_ = self._window(x - r, y - r, x + r, y + r, R)
                m = np.hypot(self.xs[is_][None, :] - x, self.ys[js][:, None] - y) - r <= R + 1e-9
                occ[0, js, is_] |= m
                occ[1, js, is_] |= m
        return occ

    def soft_ok(self, c, net, okc):
        """Cells that are blocked only by routed copper that may still be ripped up."""
        a = self.base[0][c]
        s = ((a == 0) | (a == net)) & (okc == 0)
        if self.protected:
            s &= ~self._occupied_by(self.protected, c)
        return s.astype(np.uint8)

    def soft_via(self, net, vok):
        a = self.base[0]["v"]
        s = ((a[0] == 0) | (a[0] == net)) & ((a[1] == 0) | (a[1] == net)) & ~self.base[1] & (vok == 0)
        if self.protected:
            occ = self._occupied_by(self.protected, "v")
            s &= ~(occ[0] | occ[1])
        for (vn, x, y, u) in self.vias:  # not on top of this net's own vias
            if vn == net:
                js, is_ = self._window(x, y, x, y, VIA_D + 0.1)
                s[js, is_] &= np.hypot(self.xs[is_][None, :] - x, self.ys[js][:, None] - y) > VIA_D + 0.1
        return s.astype(np.uint8)

    def conflicts(self, net, path, c, end_via=False):
        """Units whose copper is closer than the rules allow to a class c track along this node path."""
        nx, N = self.nx, self.N
        P = np.zeros(2 * N, bool)
        P[path] = True
        P = P.reshape(2, self.ny, nx)
        vias = [path[k] % N for k in range(1, len(path)) if path[k] // N != path[k - 1] // N]
        if end_via:
            vias.append(path[-1] % N)
        vxy = [((r % nx) * G, (r // nx) * G) for r in vias]
        px = [((n % N) % nx) * G for n in path]
        py = [((n % N) // nx) * G for n in path]
        bx0, bx1, by0, by1 = min(px) - 1.3, max(px) + 1.3, min(py) - 1.3, max(py) + 1.3
        R, RV = RAD[c], RAD["v"]
        out = set()
        for (tn, L, x1, y1, x2, y2, w, u) in self.tracks:
            if tn == net or u in out:
                continue
            if max(x1, x2) < bx0 or min(x1, x2) > bx1 or max(y1, y2) < by0 or min(y1, y2) > by1:
                continue
            f = self.d_seg(x1, y1, x2, y2, w / 2)
            js, is_ = self._window(min(x1, x2) - w / 2, min(y1, y2) - w / 2, max(x1, x2) + w / 2, max(y1, y2) + w / 2, R)
            if (P[L, js, is_] & (f(self.xs[is_][None, :], self.ys[js][:, None]) <= R + 1e-9)).any():
                out.add(u)
                continue
            for (vx, vy) in vxy:
                if float(f(np.float64(vx), np.float64(vy))) <= RV + 1e-9:
                    out.add(u)
                    break
        for (vn, x, y, u) in self.vias:
            if vn == net or u in out:
                continue
            if x < bx0 or x > bx1 or y < by0 or y > by1:
                continue
            r = VIA_D / 2
            js, is_ = self._window(x - r, y - r, x + r, y + r, R)
            m = np.hypot(self.xs[is_][None, :] - x, self.ys[js][:, None] - y) - r <= R + 1e-9
            if ((P[0, js, is_] | P[1, js, is_]) & m).any():
                out.add(u)
                continue
            for (vx, vy) in vxy:
                if math.hypot(vx - x, vy - y) <= max(r + RV, VIA_D + 0.1) + 1e-9:
                    out.add(u)
                    break
        return out

    def soft_cost(self, c, net):
        cost = SOFT + self.hist
        heavy = {n for n in POWER if n in self.netid and self.netid[n] != net}
        if heavy:
            cost = cost + HEAVY * self._occupied_by(heavy, c)
        return cost.reshape(-1).tolist()

    def clear_for(self, net, path, c, end_via=False):
        """Rip up whatever a soft path runs through. Returns True if anything was removed."""
        v = self.conflicts(net, path, c, end_via)
        if v:
            okf = self.ok(c, net).reshape(-1)
            h = self.hist.reshape(-1)
            for n in path:
                if not okf[n]:
                    h[n] += HIST
            self.rip(v)
            self.ripped.extend(sorted(v, key=str))  # sets of names come out in a different order every run
        return bool(v)

    def widen(self):
        """Power tracks that had to be laid narrow: make them full width wherever the copper around them allows."""
        done = 0
        for k, (net, L, x1, y1, x2, y2, w, u) in enumerate(self.tracks):
            if self.netname[net] not in POWER or w >= WIDTH["p"] - 1e-6:
                continue
            i1, j1, i2, j2 = x1 / G, y1 / G, x2 / G, y2 / G
            if max(abs(v - round(v)) for v in (i1, j1, i2, j2)) > 1e-6:
                continue
            i1, j1, i2, j2 = (int(round(v)) for v in (i1, j1, i2, j2))
            n = max(abs(i2 - i1), abs(j2 - j1))
            if n == 0 or (abs(i2 - i1) not in (0, n)) or (abs(j2 - j1) not in (0, n)):
                continue
            a = self.own["p"][L]
            si, sj = (i2 > i1) - (i2 < i1), (j2 > j1) - (j2 < j1)
            if all(a[j1 + sj * t, i1 + si * t] in (0, net) for t in range(n + 1)):
                self.tracks[k] = (net, L, x1, y1, x2, y2, WIDTH["p"], u)
                self._mark_track(self.tracks[k])
                done += 1
        return done

    # ------------------------------------------------------------ search
    def ok(self, c, net):
        a = self.own[c]
        return ((a == 0) | (a == net)).astype(np.uint8)

    def via_ok(self, net):
        a = self.own["v"]
        return (((a[0] == 0) | (a[0] == net)) & ((a[1] == 0) | (a[1] == net)) & ~self.viablock).astype(np.uint8)

    def pad_nodes(self, p, c, okc):
        """Grid nodes inside the pad from which a track of class c may leave."""
        out = []
        shrink = min(WIDTH[c] / 2, min(p["w"], p["h"]) / 2 - 0.02)
        js, is_ = self._window(*self._pad_bbox(p), 0.0)
        Xw, Yw = self.xs[is_][None, :], self.ys[js][:, None]
        inside = self._pad_dist(p, shrink)(Xw, Yw) <= 1e-6
        layers = (0, 1) if p["th"] else p["layers"]
        jj, ii = np.nonzero(inside)
        cells = [(js.start + int(a), is_.start + int(b)) for a, b in zip(jj, ii)]
        ci, cj = int(round(p["x"] / G)), int(round(p["y"] / G))
        if not cells and abs(ci * G - p["x"]) <= p_half(p)[0] - 0.02 and abs(cj * G - p["y"]) <= p_half(p)[1] - 0.02:
            cells = [(cj, ci)]
        for L in layers:
            for (j, i) in cells:
                if okc[L, j, i]:
                    out.append((L * self.ny + j) * self.nx + i)
        return out

    def search(self, okc, vok, sources, targets, hpts, max_cost=INF, soft=None, vsoft=None, scost=None):
        """A* over (layer, j, i). okc: allowed cells; vok: where a via may go, or None; targets: bytearray flags.
        soft, vsoft: cells and via sites that cost extra because something has to be ripped up to use them."""
        nx, N = self.nx, self.N
        okb = okc.tobytes()
        vb = vok.tobytes() if vok is not None else None
        sb = soft.tobytes() if soft is not None else None
        vsb = vsoft.tobytes() if vsoft is not None else None
        if sb is not None and scost is None:
            scost = [SOFT] * (2 * N)
        dist, prev = {}, {}
        heap = []
        if hpts:
            def h(n):
                r = n % N
                j, i = divmod(r, nx)
                best = INF
                for (ti, tj) in hpts:
                    dx, dy = abs(ti - i), abs(tj - j)
                    d = dx + dy + (SQ2 - 2) * min(dx, dy)
                    if d < best:
                        best = d
                return best
        else:
            def h(n):
                return 0.0
        for s in sources:
            dist[s] = 0.0
            heap.append((h(s), 0.0, s))
        heapq.heapify(heap)
        moves = ((1, 1.0), (-1, 1.0), (nx, 1.0), (-nx, 1.0), (nx + 1, SQ2), (nx - 1, SQ2), (-nx + 1, SQ2), (-nx - 1, SQ2))
        pop, push = heapq.heappop, heapq.heappush
        while heap:
            f, d, n = pop(heap)
            if d > dist.get(n, INF):
                continue
            if targets[n]:
                path = [n]
                while n in prev:
                    n = prev[n]
                    path.append(n)
                return path[::-1], d
            if d > max_cost:
                return None, d
            for dn, cst in moves:
                m = n + dn
                if okb[m]:
                    nd = d + cst
                elif sb is not None and sb[m]:
                    nd = d + cst + scost[m]
                else:
                    continue
                if nd < dist.get(m, INF):
                    dist[m] = nd
                    prev[m] = n
                    push(heap, (nd + h(m), nd, m))
            if vb is not None:
                r = n % N
                m = r if n >= N else r + N
                if vb[r]:
                    nd = d + VIA_COST
                elif vsb is not None and vsb[r]:
                    nd = d + VIA_COST + 8 * SOFT
                else:
                    continue
                if not okb[m]:
                    if sb is None or not sb[m]:
                        continue
                    nd += scost[m]
                if nd < dist.get(m, INF):
                    dist[m] = nd
                    prev[m] = n
                    push(heap, (nd + h(m), nd, m))
        return None, INF

    def _smooth(self, cells, okl):
        """Replace stair-steps with one straight run and one diagonal where the cells allow it."""
        def dogleg(a, b, diag_first):
            (j0, i0), (j1, i1) = a, b
            di, dj = i1 - i0, j1 - j0
            nd = min(abs(di), abs(dj))
            si, sj = (di > 0) - (di < 0), (dj > 0) - (dj < 0)
            out, i, j = [], i0, j0
            straight = (abs(di) - nd, si, 0) if abs(di) > abs(dj) else (abs(dj) - nd, 0, sj)
            seq = [(nd, si, sj), straight] if diag_first else [straight, (nd, si, sj)]
            for cnt, a_i, a_j in seq:
                for _ in range(cnt):
                    i, j = i + a_i, j + a_j
                    if not okl[j, i]:
                        return None
                    out.append((j, i))
            return out

        out, a = [cells[0]], 0
        while a < len(cells) - 1:
            done = False
            for b in range(min(len(cells) - 1, a + 400), a + 1, -1):
                for first in (True, False):
                    seg = dogleg(cells[a], cells[b], first)
                    if seg is not None:
                        out.extend(seg)
                        a, done = b, True
                        break
                if done:
                    break
            if not done:
                a += 1
                out.append(cells[a])
        return out

    def commit(self, net, path, c, okc):
        """Turn a node path into tracks and vias. Returns the nodes now belonging to the net."""
        nx, ny, N = self.nx, self.ny, self.N
        runs, cur, curL = [], [], None
        for n in path:
            L, r = divmod(n, N)
            j, i = divmod(r, nx)
            if L != curL:
                if cur:
                    runs.append((curL, cur))
                    self.add_via(net, i, j)
                cur, curL = [], L
            cur.append((j, i))
        runs.append((curL, cur))
        nodes = []
        for L, cells in runs:
            if len(cells) > 2:
                cells = self._smooth(cells, okc[L])
            pts = [(cells[0][1] * G, cells[0][0] * G)]
            for k in range(1, len(cells)):
                if k == len(cells) - 1 or (cells[k][0] - cells[k - 1][0], cells[k][1] - cells[k - 1][1]) != \
                        (cells[k + 1][0] - cells[k][0], cells[k + 1][1] - cells[k][1]):
                    pts.append((cells[k][1] * G, cells[k][0] * G))
            self.add_track(net, L, pts, c)
            nodes += [(L * ny + j) * nx + i for (j, i) in cells]
        return nodes

    def stub(self, p, net, node, c):
        """Short piece from a pad's centre to the grid node the route used, so the joint is in the pad's middle."""
        L, r = divmod(node, self.N)
        j, i = divmod(r, self.nx)
        x, y = i * G, j * G
        if abs(x - p["x"]) < 1e-6 and abs(y - p["y"]) < 1e-6:
            return
        hw, hh = p_half(p)
        if abs(x - p["x"]) <= hw and abs(y - p["y"]) <= hh and min(p["w"], p["h"]) < 0.5:
            sx = p["x"] if hw < hh else x  # slide along the long axis only: stay centred in a narrow pad
            sy = p["y"] if hh <= hw else y
            self.add_seg(net, L, x, y, sx, sy, min(WIDTH[c], min(p["w"], p["h"])))

    # ------------------------------------------------------------ strategies
    def allowed(self, c, net, soft):
        okc = self.ok(c, net)
        sfc = self.soft_ok(c, net, okc) if soft else None
        return okc, sfc, (okc | sfc if soft else okc)

    def escape(self, p, net, c, soft=False):
        """A fine-pitch pad cannot take a wide track: leave it with a narrow one until the wide one fits."""
        for e in ("e", "s"):
            if WIDTH[e] >= WIDTH[c]:
                continue
            oke, sfe, alle = self.allowed(e, net, soft)
            src = self.pad_nodes(p, e, alle)
            if not src:
                continue
            tflag = bytearray(self.allowed(c, net, soft)[2].tobytes())
            if not p["th"]:  # stay on the pad's own layer
                other = 1 - p["layers"][0]
                tflag[other * self.N:(other + 1) * self.N] = bytes(self.N)
            path, d = self.search(oke, None, src, tflag, None, max_cost=160 if soft else 45, soft=sfe,
                                  scost=self.soft_cost(e, net) if soft else None)
            if path:
                if soft:
                    a = self.clear_for(net, path, e)
                    b = self.clear_for(net, path[-1:], c)
                    if a or b:
                        oke = self.ok(e, net)
                self.stub(p, net, path[0], e)
                self.commit(net, path, e, oke)
                return [path[-1]]
        return []

    def access(self, p, net, c, soft=False):
        nodes = self.pad_nodes(p, c, self.allowed(c, net, soft)[2])
        if not nodes and c != "s":
            nodes = self.escape(p, net, c, soft)
        return nodes

    def fanout(self, p, soft=False):
        """Ground or 3.3 V surface pad: shortest stub to a via into the plane, or to one already there."""
        net = p["id"]
        self.unit = ("fan", p["idx"])
        vok = self.via_ok(net)
        if soft:
            vok = vok | self.soft_via(net, vok)
        have = self.net_vias.get(net, set())
        for c, limit in (("p", 14), ("e", 30), ("s", 60), ("s", 250)):
            if min(p["w"], p["h"]) < WIDTH[c] - 0.01 and c != "s":
                continue
            okc, sfc, allc = self.allowed(c, net, soft)
            src = self.pad_nodes(p, c, allc)
            if not src:
                continue
            L = p["layers"][0]
            t = np.zeros((2, self.ny, self.nx), np.uint8)
            t[L] = vok & allc[L] & allc[1 - L]
            tflag = bytearray(t.tobytes())
            for cell in have:
                tflag[L * self.N + cell] = 1
            path, d = self.search(okc, None, src, tflag, None, max_cost=limit * (4 if soft else 1), soft=sfc,
                                  scost=self.soft_cost(c, net) if soft else None)
            if path:
                end = path[-1] % self.N
                new_via = end not in have
                if soft and self.clear_for(net, path, c, end_via=new_via):
                    okc = self.ok(c, net)
                self.stub(p, net, path[0], c)
                if len(path) > 1:
                    self.commit(net, path, c, okc)
                if new_via:
                    j, i = divmod(end, self.nx)
                    self.add_via(net, i, j)
                return True
        return False

    def route_net(self, name, soft=False):
        net = self.netid[name]
        self.unit = name
        c = "p" if name in POWER else "e" if name in MEDIUM else "s"
        pins = [p for p in self.pads if p["id"] == net]
        if len(pins) < 2:
            return True
        # start from the pin nearest the middle of the net
        mx = sum(p["x"] for p in pins) / len(pins)
        my = sum(p["y"] for p in pins) / len(pins)
        pins.sort(key=lambda p: (p["x"] - mx) ** 2 + (p["y"] - my) ** 2)
        acc = {}
        for k, p in enumerate(pins):
            acc[k] = self.access(p, net, c, soft)
            if not acc[k] and c != "s":
                acc[k] = self.access(p, net, "s", soft)
        tree = set(acc[0])
        todo = set(range(1, len(pins)))
        self.why.pop(name, None)
        if not tree:
            self.why[name] = [pins[0]["ref"] + "." + pins[0]["num"] + " (no way out of the pad)"]
            return False
        while todo:
            best = None
            for cc in FALLBACK[c]:
                okc, sfc, allc = self.allowed(cc, net, soft)
                vok = self.via_ok(net)
                vsf = self.soft_via(net, vok) if soft else None
                flat = allc.reshape(-1)
                tflag = bytearray(2 * self.N)
                owner = {}
                for k in todo:
                    for n in acc[k]:
                        tflag[n] = 1
                        owner[n] = k
                src = [n for n in tree if flat[n]]
                hpts = [(int(round(pins[k]["x"] / G)), int(round(pins[k]["y"] / G))) for k in todo]
                if not src or not owner:
                    continue
                path, d = self.search(okc, vok, src, tflag, hpts if len(hpts) <= 6 else None, soft=sfc, vsoft=vsf,
                                      scost=self.soft_cost(cc, net) if soft else None)
                if path:
                    best = (path, cc, okc, owner)
                    break
            if not best:
                self.why[name] = [pins[k]["ref"] + "." + pins[k]["num"] for k in sorted(todo)]
                return False
            path, cc, okc, owner = best
            if soft and self.clear_for(net, path, cc):
                okc = self.ok(cc, net)
            k = owner[path[-1]]
            self.stub(pins[k], net, path[-1], cc)
            for q, pk in enumerate(pins):
                if q not in todo and path[0] in acc[q]:
                    self.stub(pk, net, path[0], cc)
                    break
            tree.update(self.commit(net, path, cc, okc))
            tree.update(acc[k])
            todo.discard(k)
        return True

    def do(self, unit, soft=False):
        self.rip({unit})
        if isinstance(unit, tuple):
            return self.fanout(self.pads[unit[1]], soft)
        return self.route_net(unit, soft)

    def label(self, unit):
        if isinstance(unit, tuple):
            p = self.pads[unit[1]]
            return "%s %s.%s" % (p["net"], p["ref"], p["num"])
        return unit + (" " + " ".join(self.why[unit]) if unit in self.why else "")

    def run(self, order=None):
        t0 = time.time()
        fails = []
        # planes first: short stubs, and the vias they need are the least movable things on the board
        for name in PLANES:
            if name not in self.netid:
                continue
            net = self.netid[name]
            pins = [p for p in self.pads if p["id"] == net and not p["th"]]
            pins.sort(key=lambda p: min(p["w"], p["h"]))  # fine pitch first
            for p in pins:
                if not self.fanout(p):
                    fails.append(("fan", p["idx"]))
        names = [n for n in self.netid if n not in PLANES]

        def span(n):
            ps = [p for p in self.pads if p["net"] == n]
            return (max(p["x"] for p in ps) - min(p["x"] for p in ps)) + (max(p["y"] for p in ps) - min(p["y"] for p in ps))
        if order is None:
            order = sorted(names, key=lambda n: (0 if n in POWER else 1, span(n)))
        for name in order:
            if not self.route_net(name):
                fails.append(name)
        first = len(fails)
        # whatever did not fit pushes other copper out of its way; what was pushed is routed again
        queue, tries, stuck, rips, ops = collections.deque(fails), collections.Counter(), [], 0, 0
        while queue and ops < 400:
            u = queue.popleft()
            ops += 1
            tries[u] += 1
            self.ripped = []
            if not self.do(u, soft=True):
                if tries[u] < 4:
                    queue.append(u)
                else:
                    stuck.append(u)
            for v in dict.fromkeys(self.ripped):
                rips += 1
                if v in stuck:
                    stuck.remove(v)
                    tries[v] = 0
                if not self.do(v) and v not in queue:
                    queue.append(v)
        stuck += list(queue)
        self.failed = stuck
        wide = self.widen()
        self.log("  routed in %.0f s: %d segments, %d vias, %d did not fit at first, %d rip-ups, %d failures"
                 % (time.time() - t0, len(self.tracks), len(self.vias), first, rips, len(self.failed))
                 + ", %d power segments widened" % wide)
        return order


def p_half(p):
    a = p["ang"] % 180
    return (p["w"] / 2, p["h"] / 2) if abs(a) < 1 else (p["h"] / 2, p["w"] / 2)


# ---------------------------------------------------------------------- into KiCad
def run(board, geo, nets, K, V):
    ox, oy = K(0, geo["h"])  # router frame: y down from the board's top-left corner

    def P(x, y):
        return V(ox + x, oy + y)

    r = Router(geo)
    base = r.snapshot()
    order, best = None, None
    for attempt in range(2):
        r.restore(base)
        order = r.run(order)
        fails = [r.label(f) for f in r.failed]
        if best is None or len(fails) < len(best[0]):
            best = (fails, list(r.tracks), list(r.vias))
        if not fails:
            break
        bad = [f for f in r.failed if not isinstance(f, tuple)]
        order = bad + [n for n in order if n not in bad]
    fails, tracks, vias = best
    for f in fails:
        print("  UNROUTED", f)
    thin = collections.Counter()
    for (net, layer, x1, y1, x2, y2, w, u) in tracks:
        if r.netname[net] in POWER and w < WIDTH["p"] - 1e-6:
            thin[(r.netname[net], w)] += math.hypot(x2 - x1, y2 - y1)
    for (n, w), length in sorted(thin.items()):
        if length > 1.0:
            print("  note: %s has %.1f mm at %.2f mm width" % (n, length, w))
    layer_id = (pcbnew.F_Cu, pcbnew.B_Cu)
    for (net, layer, x1, y1, x2, y2, w, _) in tracks:
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(P(x1, y1))
        t.SetEnd(P(x2, y2))
        t.SetWidth(FromMM(w))
        t.SetLayer(layer_id[layer])
        t.SetNet(nets[r.netname[net]])
        board.Add(t)
    for (net, x, y, _) in vias:
        v = pcbnew.PCB_VIA(board)
        v.SetPosition(P(x, y))
        v.SetViaType(pcbnew.VIATYPE_THROUGH)
        v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
        try:
            v.SetWidth(pcbnew.F_Cu, FromMM(VIA_D))
        except TypeError:
            v.SetWidth(FromMM(VIA_D))
        v.SetDrill(FromMM(VIA_H))
        v.SetNet(nets[r.netname[net]])
        board.Add(v)
    add_zones(board, geo, nets, P)
    return fails


def add_zones(board, geo, nets, P):
    m = 0.5
    for name, layer, netname in (("ground plane", pcbnew.In1_Cu, "GND"), ("3.3 V plane", pcbnew.In2_Cu, "3V3"),
                                 ("top ground", pcbnew.F_Cu, "GND"), ("bottom ground", pcbnew.B_Cu, "GND")):
        z = pcbnew.ZONE(board)
        z.SetLayer(layer)
        z.SetNet(nets[netname])
        z.SetZoneName(name)
        o = z.Outline()
        o.NewOutline()
        for (x, y) in ((-m, -m), (geo["w"] + m, -m), (geo["w"] + m, geo["h"] + m), (-m, geo["h"] + m)):
            pt = P(x, y)
            o.Append(pt.x, pt.y)
        z.SetLocalClearance(FromMM(0.2))
        z.SetMinThickness(FromMM(0.2))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(FromMM(0.2))
        z.SetThermalReliefSpokeWidth(FromMM(0.3))
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        board.Add(z)
    bds = board.GetDesignSettings()  # the filler reads these; the project file is written later
    bds.m_MinClearance = FromMM(0.127)
    bds.m_HoleClearance = FromMM(0.2)
    bds.m_HoleToHoleMin = FromMM(0.25)
    bds.m_CopperEdgeClearance = FromMM(0.3)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
