"""Where a procedure's fixes are, from the figures printed on its plate.

A plate gives each fix's place several ways at once: the track and distance of each leg, a DME distance from
a surveyed station, the profile's distances between fixes and to the runway threshold, the final course to
the threshold, and the drawing itself, which is to scale but moved about where labels crowd. This module
finds the positions that fit the printed figures best (least squares, in nautical miles east and north of
the aerodrome), then asks of each fix whether the printed figures alone place it, whether a second,
independent reading agrees, and how far each figure and the drawing are from the answer.

Observations, with the uncertainty each is given:
  distance between two fixes        0.05 NM   (printed to a tenth)
  track between two fixes           0.7 deg   (printed to a degree, magnetic; the variation is applied)
  DME distance from a station       0.05 NM   (slant range, corrected for the fix's height above the station)
  distance to the threshold         0.05 NM   (the profile's last distance; the threshold is surveyed)
  final course to the threshold     0.7 deg
  the drawing                       0.3 NM    (only to start from, and as a check: the whole drawing is free
                                               to move, and it never moves a fix the figures place)

A fix is accepted when
  1. the printed figures alone place it to within ACCEPT_SIGMA_NM (one standard deviation), and
  2. a second, independent reading agrees: either the figures place it twice over (take away any one
     printed figure, anywhere in the procedure, and the rest still place it within ACCEPT_SIGMA_NM, with
     every figure within FIGURE_TOLERANCE of the answer), or the drawing, read on its own scale, puts it
     within DRAWN_TOLERANCE_NM of the answer. Counting figures is not enough: a distance to a fix that is
     itself placed only through this one, or two readings that both hang on one threshold distance, add
     nothing. tools/plates/faacheck.py found both on FAA plates, where CIFP shows the answer;
  3. and no figure about it misses by more than FIGURE_TOLERANCE, and the drawing, which can be displaced
     where labels crowd, is within DRAWN_GROSS_NM (a check that the right label went with the right symbol).
Anything else is withheld, with the reason.
"""
import math

import numpy as np

SIGMA = {"distance": 0.05, "track": 0.7, "known": 0.05, "bearing": 0.7, "at_e": 0.08, "at_n": 0.08, "drawn": 0.3,
         "anchor": 0.5}
ACCEPT_SIGMA_NM = 0.15
FIGURE_TOLERANCE = {"distance": 0.1, "known": 0.1, "track": 1.5, "bearing": 1.5, "at_e": 0.2, "at_n": 0.2}
DRAWN_TOLERANCE_NM = 0.5
DRAWN_GROSS_NM = 1.5
FT_PER_NM = 6076.1
THRESHOLD_TOLERANCE_NM = 0.15  # How far a surveyed threshold may sit from where the plate's figures put it.
FREED_PRIOR_NM = 5.0  # A freed point is held loosely where it was surveyed, so it stays put where figures leave it free.


class Network:
    def __init__(self):
        self.names = []          # Unknown points
        self.drawn = {}          # name -> (e, n) NM, drawing coordinates (one arbitrary origin)
        self.obs = []            # (kind, data, sigma, source)
        self.anchor = None       # ((e, n) the drawing's aerodrome symbol, (E, N) where the aerodrome is)

    def point(self, name, drawn=None, start=None):
        """An unknown point; `drawn` where the drawing has it, `start` a first guess on the ground for a point
        the drawing does not show (a fix named only in the profile)."""
        if name not in self.names:
            self.names.append(name)
        if drawn is not None:
            self.drawn[name] = drawn
        if start is not None:
            self.starts = getattr(self, "starts", {})
            self.starts[name] = start

    def distance(self, a, b, nm, source):
        self.obs.append(("distance", (a, b, nm), SIGMA["distance"], source))

    def track(self, a, b, true_deg, source):
        self.obs.append(("track", (a, b, true_deg), SIGMA["track"], source))

    def dme(self, a, station_en, nm, height_nm, source):
        horizontal = math.sqrt(max(nm * nm - height_nm * height_nm, 0))
        self.obs.append(("known", (a, tuple(station_en), horizontal), SIGMA["known"], source))

    def known_distance(self, a, point_en, nm, source):
        self.obs.append(("known", (a, tuple(point_en), nm), SIGMA["known"], source))

    def at(self, a, point_en, source):
        """The point is where another plate's figures put it."""
        self.obs.append(("at_e", (a, tuple(point_en), point_en[0]), SIGMA["at_e"], source))
        self.obs.append(("at_n", (a, tuple(point_en), point_en[1]), SIGMA["at_n"], source))

    def bearing_to(self, a, point_en, true_deg, source):
        """The track from a to a surveyed point (the final course to the threshold)."""
        self.obs.append(("bearing", (a, tuple(point_en), true_deg), SIGMA["bearing"], source))

    # ---- Solving ------------------------------------------------------------------------------------------
    def _rows(self, x, drawn_sigma=None):
        """Residuals (in sigmas) and their Jacobian rows, for the state x = [e0, n0, e1, n1, ..., te, tn]."""
        idx = {n: i for i, n in enumerate(self.names)}
        k = len(self.names)
        res, jac, tags = [], [], []
        for kind, data, sigma, source in self.obs:
            row = np.zeros(2 * k + 2)
            if kind in ("at_e", "at_n", "prior_e", "prior_n"):
                a, p, v = data
                c = 0 if kind.endswith("_e") else 1
                res.append((x[2 * idx[a] + c] - v) / sigma)
                row[2 * idx[a] + c] = 1.0
                jac.append(row / sigma)
                tags.append((kind, data, source))
                continue
            if kind in ("distance", "track"):
                a, b, v = data
                ia, ib = idx[a], idx[b]
                pa, pb = (x[2 * ia], x[2 * ia + 1]), (x[2 * ib], x[2 * ib + 1])
            else:
                a, p, v = data
                ia, ib = idx[a], None
                pa, pb = (x[2 * ia], x[2 * ia + 1]), p
            de, dn = pb[0] - pa[0], pb[1] - pa[1]
            if kind in ("distance", "known"):
                d = math.hypot(de, dn) or 1e-9
                res.append((d - v) / sigma)
                ge, gn = de / d, dn / d       # d(d)/d(pb)
            else:
                d2 = de * de + dn * dn or 1e-9
                brg = math.degrees(math.atan2(de, dn))
                res.append(((brg - v + 180) % 360 - 180) / sigma)
                g = math.degrees(1) / d2
                ge, gn = dn * g, -de * g      # d(brg)/d(pb)
            if ib is not None:
                row[2 * ib], row[2 * ib + 1] = ge, gn
            row[2 * ia], row[2 * ia + 1] = -ge, -gn
            jac.append(row / sigma)
            tags.append((kind, data, source))
        if drawn_sigma:
            s = drawn_sigma
            for name, (de, dn) in self.drawn.items():
                i = idx[name]
                for c, v in ((0, de), (1, dn)):
                    row = np.zeros(2 * k + 2)
                    res.append((x[2 * i + c] - (v + x[2 * k + c])) / s)
                    row[2 * i + c] = 1 / s
                    row[2 * k + c] = -1 / s
                    jac.append(row)
                    tags.append(("drawn", (name, c), "drawing"))
            if self.anchor:
                (ae, an), (we, wn) = self.anchor
                sa = SIGMA["anchor"] * drawn_sigma / SIGMA["drawn"]
                for c, (av, wv) in enumerate(((ae, we), (an, wn))):
                    row = np.zeros(2 * k + 2)
                    res.append((av + x[2 * k + c] - wv) / sa)
                    row[2 * k + c] = 1 / sa
                    jac.append(row)
                    tags.append(("anchor", c, "aerodrome symbol"))
        return np.array(res), np.array(jac), tags

    def _start(self):
        """Where to put the drawing first: the shift that best fits the figures tied to the ground (DME and
        threshold distances, and the aerodrome), found by a coarse search so the solution cannot settle on
        the wrong side of an arc."""
        ties = [(d[0], d[1], d[2]) for kind, d, _, _ in self.obs if kind == "known" and d[0] in self.drawn]
        best, best_cost = (0.0, 0.0), None
        if self.anchor:
            (ae, an), (we, wn) = self.anchor
            best = (we - ae, wn - an)
        if not ties:
            return best
        centre = best
        for span, step in ((60.0, 1.0), (2.0, 0.05)):
            n = int(span / step)
            for i in range(-n, n + 1):
                for j in range(-n, n + 1):
                    te, tn = centre[0] + i * step, centre[1] + j * step
                    cost = 0.0
                    for name, (pe, pn), nm in ties:
                        de, dn = self.drawn[name]
                        cost += (math.hypot(de + te - pe, dn + tn - pn) - nm) ** 2
                    if self.anchor:
                        cost += 0.01 * ((ae + te - we) ** 2 + (an + tn - wn) ** 2)
                    if best_cost is None or cost < best_cost:
                        best, best_cost = (te, tn), cost
            centre = best
        return best

    def _iterate(self, x, drawn_sigma):
        """Levenberg-Marquardt: a step is taken only if it lowers the misfit, and is shortened until it does."""
        lam = 1e-3
        r, J, _ = self._rows(x, drawn_sigma)
        if not len(r):
            return x
        cost = float(r @ r)
        for _ in range(200):
            A = J.T @ J
            g = J.T @ r
            step = np.linalg.solve(A + lam * np.diag(np.diag(A) + 1e-9), -g)
            big = np.abs(step).max()
            if big > 2.0:
                step *= 2.0 / big   # Never more than 2 NM at once.
            x_new = x + step
            r_new, J_new, _ = self._rows(x_new, drawn_sigma)
            cost_new = float(r_new @ r_new)
            if cost_new < cost:
                x, r, J, cost = x_new, r_new, J_new, cost_new
                lam = max(lam / 3, 1e-9)
                if np.abs(step).max() < 1e-7:
                    break
            else:
                lam *= 4
                if lam > 1e9:
                    break
        return x

    def solve(self):
        """First with the drawing holding everything in place, then with the printed figures in charge: the
        drawing stays only as a weak hold (5 NM) on what the figures leave free."""
        k = len(self.names)
        t = self._start()
        x = np.zeros(2 * k + 2)
        x[2 * k], x[2 * k + 1] = t
        starts = getattr(self, "starts", {})
        for i, n in enumerate(self.names):
            if n in self.drawn:
                de, dn = self.drawn[n]
                x[2 * i], x[2 * i + 1] = de + t[0], dn + t[1]
            else:
                x[2 * i], x[2 * i + 1] = starts.get(n, (0.0, 0.0))
        x = self._iterate(x, SIGMA["drawn"])
        self.x_drawn = x.copy()
        self.x = self._iterate(x, 5.0)
        return self.x

    def freed(self, point_en, name):
        """A copy in which a surveyed point is unknown, called `name`: the figures printed to it (a distance to
        the threshold, the final course to it) become figures to that point. Solving the copy says where the
        plate's own figures put the point, to check the survey it was taken from."""
        out = Network()
        out.names = list(self.names) + [name]
        out.drawn = dict(self.drawn)
        out.anchor = self.anchor
        out.starts = dict(getattr(self, "starts", {}))
        out.starts[name] = tuple(point_en)
        p = tuple(point_en)
        for kind, data, sigma, source in self.obs:
            if kind == "known" and data[1] == p:
                out.obs.append(("distance", (data[0], name, data[2]), SIGMA["distance"], source))
            elif kind == "bearing" and data[1] == p:
                out.obs.append(("track", (data[0], name, data[2]), SIGMA["track"], source))
            else:
                out.obs.append((kind, data, sigma, source))
        # Held loosely where it was surveyed. Without this, where the figures place it along one line only (one
        # DME), the solver is free to slide it a mile along the other, and on a DME's circle that slide also
        # moves it along the line the figures do place: a false miss of 0.44 NM at CYYZ ILS 05. It is not a
        # figure: it counts for nothing in the report.
        out.obs.append(("prior_e", (name, p, p[0]), FREED_PRIOR_NM, "surveyed position, loosely"))
        out.obs.append(("prior_n", (name, p, p[1]), FREED_PRIOR_NM, "surveyed position, loosely"))
        return out

    def report(self):
        """Per point: where it is, how well the printed figures alone place it, each figure's miss, the
        drawing's miss, and whether it is accepted (or why not)."""
        k = len(self.names)
        x = self.x
        r, J, tags = self._rows(x)
        Jp = J[:, :2 * k] if len(J) else np.zeros((0, 2 * k))
        info = Jp.T @ Jp
        cov = np.linalg.inv(info + 1e-8 * np.eye(2 * k))
        # Where the drawing alone puts each point, once the drawing as a whole is laid on the answer.
        drawn_names = [n for n in self.names if n in self.drawn]
        shift = None
        if drawn_names:
            idx = {n: i for i, n in enumerate(self.names)}
            de = [x[2 * idx[n]] - self.drawn[n][0] for n in drawn_names]
            dn = [x[2 * idx[n] + 1] - self.drawn[n][1] for n in drawn_names]
            shift = (float(np.median(de)), float(np.median(dn)))
        sigmas = {n: math.sqrt(max(cov[2 * i, 2 * i], 0) + max(cov[2 * i + 1, 2 * i + 1], 0))
                  for i, n in enumerate(self.names)}
        # Placed twice over: still placed when any one printed figure is taken away. One figure is one group of
        # rows: a course printed once and used along several legs is one figure; two distances that happen to
        # print the same number are two.
        groups = {}
        for row_i, (kind, data, source) in enumerate(tags):
            if kind.startswith("prior"):
                continue
            key = source if kind in ("track", "bearing") else (source, kind, data[0], data[1] if kind == "distance" else None)
            groups.setdefault(key, []).append(row_i)
        worst = {n: 0.0 for n in self.names}
        for rows in groups.values():
            keep = np.ones(len(tags), bool)
            keep[rows] = False
            Jk = Jp[keep]
            cov_k = np.linalg.inv(Jk.T @ Jk + 1e-8 * np.eye(2 * k))
            for i, n in enumerate(self.names):
                sk = math.sqrt(max(cov_k[2 * i, 2 * i], 0) + max(cov_k[2 * i + 1, 2 * i + 1], 0))
                worst[n] = max(worst[n], sk)
        out = {}
        for i, n in enumerate(self.names):
            sigma = sigmas[n]
            figures = []
            for (kind, data, source), v in zip(tags, r):
                if kind.startswith("prior"):
                    continue
                if n == data[0] or kind in ("distance", "track") and n == data[1]:
                    unit = SIGMA[kind]
                    miss = float(v * unit)
                    figures.append({"kind": kind, "source": source, "value": data[2], "miss": round(miss, 3),
                                    "ok": abs(miss) <= FIGURE_TOLERANCE[kind]})
                    if kind in ("distance", "track"):
                        other = data[1] if n == data[0] else data[0]
                        figures[-1]["to"] = other
                        if sigmas.get(other, 0) > ACCEPT_SIGMA_NM:
                            figures[-1]["to_free_point"] = True
            # Spare figures: how many more there are than the two a point needs, counting only those that
            # constrain it (a figure tied to an unplaced point does not).
            # The same printed figure used twice (a final course along two legs) counts once.
            # A figure to a point that is itself free agrees with anything, so it is no reading at all.
            spare = len({f["source"] for f in figures if not f.get("to_free_point")}) - 2
            drawn_miss = None
            if n in self.drawn and shift is not None:
                drawn_miss = math.hypot(x[2 * i] - self.drawn[n][0] - shift[0], x[2 * i + 1] - self.drawn[n][1] - shift[1])
            placed = sigma <= ACCEPT_SIGMA_NM
            all_ok = all(f["ok"] for f in figures)
            redundant = worst[n] <= ACCEPT_SIGMA_NM and all_ok
            drawn_agrees = drawn_miss is not None and drawn_miss <= DRAWN_TOLERANCE_NM
            gross_ok = drawn_miss is None or drawn_miss <= DRAWN_GROSS_NM
            why = None
            if not figures:
                why = "no printed figure places it"
            elif not placed:
                why = ("the printed figures do not fix it" if sigma > 1
                       else f"the printed figures place it only to {sigma:.2f} NM")
            elif not all_ok:
                bad = next(f for f in figures if not f["ok"])
                why = f"a printed {bad['kind']} ({bad['source']}) misses by {abs(bad['miss']):.2f}"
            elif not gross_ok:
                why = f"the drawing puts it {drawn_miss:.1f} NM away"
            elif not (redundant or drawn_agrees):
                why = "only one reading places it" if drawn_miss is None else \
                    f"only one reading places it, and the drawing is {drawn_miss:.2f} NM off"
            out[n] = {"e": float(x[2 * i]), "n": float(x[2 * i + 1]), "sigma_nm": round(min(sigma, 99), 3),
                      "sigma_without_any_one_nm": round(min(worst[n], 99), 3),
                      "cov_en": [[float(cov[2 * i, 2 * i]), float(cov[2 * i, 2 * i + 1])],
                                 [float(cov[2 * i + 1, 2 * i]), float(cov[2 * i + 1, 2 * i + 1])]],
                      "figures": figures, "spare": spare, "drawn_miss_nm": None if drawn_miss is None else round(drawn_miss, 3),
                      "accepted": why is None, "withheld": why,
                      "second_reading": "spare figures" if redundant else "drawing" if drawn_agrees else None}
        # A fix placed from another that a figure or the drawing shows to be wrong is wrong with it: a misread
        # distance moved CYSN's PELPA 4 NM, and the two fixes hung off it came out 4 NM off too, with their own
        # figures and the drawing laid on them all agreeing.
        doubtful = {n for n, o in out.items() if not o["accepted"] and o["withheld"]
                    and ("misses by" in o["withheld"] or "the drawing puts it" in o["withheld"])}
        changed = True
        while changed:
            changed = False
            for n, o in out.items():
                if not o["accepted"]:
                    continue
                bad = next((f["to"] for f in o["figures"] if f.get("to") in doubtful and not f.get("to_free_point")), None)
                if bad:
                    o["accepted"], o["withheld"], o["second_reading"] = False, f"it leans on {bad}, which is withheld", None
                    doubtful.add(n)
                    changed = True
        return out
