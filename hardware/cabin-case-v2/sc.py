"""Thin wrapper that writes SolidCraft command scripts and runs them with solidcraft-cli."""
import json
import math
import os
import subprocess

CLI = os.environ.get("SOLIDCRAFT_CLI", r"C:\Program Files\SolidCraft\solidcraft-cli.exe")


class Script:
    def __init__(self):
        self.cmds = []
        self.sketches = []
        self._n = 0

    def c(self, command, **params):
        if command == "sketch.create" and params.get("name"):
            self.sketches.append(params["name"])
        self.cmds.append({"command": command, "params": params})
        return len(self.cmds) - 1

    def uid(self, stem):
        self._n += 1
        return f"{stem}{self._n}"

    # ---- primitives
    def box(self, name, x0, y0, z0, x1, y1, z1, op="new_body", targets=None):
        p = dict(length=abs(x1 - x0), width=abs(y1 - y0), height=abs(z1 - z0),
                 corner=[min(x0, x1), min(y0, y1), min(z0, z1)], operation=op)
        if op == "new_body":
            p["body_name"] = name
        else:
            p["targets"] = targets or [name]
        self.c("solid.box", **p)

    def cyl(self, name, x, y, z0, z1, d, op="new_body", targets=None, axis="Z"):
        base = [x, y, min(z0, z1)] if axis == "Z" else ([min(z0, z1), x, y] if axis == "X" else [x, min(z0, z1), y])
        p = dict(diameter=d, height=abs(z1 - z0), base=base, axis=axis, operation=op)
        if op == "new_body":
            p["body_name"] = name
        else:
            p["targets"] = targets or [name]
        self.c("solid.cylinder", **p)

    def cone(self, name, x, y, z0, z1, d0, d1, op="new_body", targets=None):
        p = dict(diameter=d0, top_diameter=d1, height=z1 - z0, base=[x, y, z0], operation=op)
        if op == "new_body":
            p["body_name"] = name
        else:
            p["targets"] = targets or [name]
        self.c("solid.cone", **p)

    def spline_sketch(self, z, pts, name=None):
        name = name or self.uid("sk")
        self.c("sketch.create", plane="XY", offset=str(z), name=name)
        self.c("sketch.spline.fit_point", points=pts, periodic=True)
        self.c("sketch.finish")
        return name

    def poly_sketch(self, z, pts, name=None):
        name = name or self.uid("sk")
        self.c("sketch.create", plane="XY", offset=str(z), name=name)
        self.c("sketch.line", points=[list(p) for p in pts], closed=True)
        self.c("sketch.finish")
        return name

    def xz_sketch(self, y, pts, name=None):
        """Closed polygon drawn in side view: points are (X, Z), on the plane Y = y. Extrude "positive" goes toward +Y."""
        name = name or self.uid("sk")
        self.c("sketch.create", plane="XZ", offset=str(y), name=name)
        self.c("sketch.line", points=[[p[0], -p[1]] for p in pts], closed=True)
        self.c("sketch.finish")
        return name

    def sphere(self, name, x, y, z, d, op="new_body", targets=None):
        p = dict(diameter=d, center=[x, y, z], operation=op)
        if op == "new_body":
            p["body_name"] = name
        else:
            p["targets"] = targets or [name]
        self.c("solid.sphere", **p)

    def extrude(self, sketch, name, dist, direction="negative", op="new_body", targets=None):
        p = dict(sketch=sketch, distance=str(dist), direction=direction, operation=op)
        if op == "new_body":
            p["body_name"] = name
        else:
            p["targets"] = targets or [name]
        self.c("solid.extrude", **p)

    def loft(self, a, b, name, op="join"):
        p = dict(sections=[{"sketch": a}, {"sketch": b}], operation=op)
        if op == "new_body":
            p["body_name"] = name
        else:
            p["targets"] = [name]
        self.c("solid.loft", **p)

    def loftn(self, sketches, name, op="new_body"):
        """One smooth loft through several sections, in order."""
        p = dict(sections=[{"sketch": k} for k in sketches], operation=op)
        if op == "new_body":
            p["body_name"] = name
        else:
            p["targets"] = [name]
        self.c("solid.loft", **p)

    def combine(self, target, tools, op="cut", keep=False):
        self.c("solid.combine", target=target, tools=list(tools), operation=op, keep_tools=keep)

    def copy(self, body, name):
        self.c("solid.move", bodies=[body], translate=[0, 0, 0], copy=True, body_name=name)

    def move(self, bodies, translate=(0, 0, 0), axis=None, angle=None, origin=None, copy=False, name=None):
        p = dict(bodies=list(bodies), translate=list(translate), copy=copy)
        if axis is not None:
            p.update(axis=list(axis), angle=f"{angle} deg", origin=list(origin or (0, 0, 0)))
        if name:
            p["body_name"] = name
        self.c("solid.move", **p)

    def color(self, bodies, color, opacity=1.0):
        self.c("appearance.assign", bodies=list(bodies), color=color, opacity=opacity)

    # ---- run
    def run(self, workdir, stem, save=True, outs=(), quiet=False):
        os.makedirs(workdir, exist_ok=True)
        path = os.path.join(workdir, stem + ".script.json")
        cmds = list(self.cmds)
        if self.sketches:   # construction sketches stay in the design but out of the pictures
            cmds.append({"command": "browser.visibility", "params": {"visible": False, "items": list(self.sketches)}})
        with open(path, "w", encoding="utf-8") as f:
            json.dump({"commands": cmds}, f)
        args = [CLI, "run", path, "--results"]
        sc = os.path.join(workdir, stem + ".sc")
        if save:
            args += ["--save", sc]
        for o in outs:
            args += ["--out", o]
        r = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")
        try:
            res = json.loads(r.stdout)
        except Exception:
            tail = (r.stdout or "")[-1500:] + "\n" + (r.stderr or "")[-3000:]
            raise RuntimeError(f"SolidCraft run failed for {stem}:\n{tail}")
        problems = []
        for i, x in enumerate(res):
            if isinstance(x, dict) and (x.get("error") or x.get("warning")):
                problems.append((i, cmds[i]["command"], x.get("error"), x.get("warning")))
        if problems and not quiet:
            for p in problems:
                print("  !", p)
        return res, sc


def snapshot(design, out, view="iso", width=1600, height=1000, camera=None, bodies=None, section=None, grid=False, quality="fine"):
    args = [CLI, "snapshot", "--in", design, "--out", out, "--width", str(width), "--height", str(height), "--quality", quality]
    if camera:
        args += ["--camera", json.dumps(camera)]
    else:
        args += ["--view", view]
    if not grid:
        args += ["--no-grid", "--no-axes"]
    for b in bodies or []:
        args += ["--body", b]
    if section:
        args += ["--section", section]
    r = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        print("snapshot failed:", (r.stderr or r.stdout)[-800:])


def measure(design):
    r = subprocess.run([CLI, "eval", "--in", design], capture_output=True, text=True, encoding="utf-8", errors="replace")
    return json.loads(r.stdout)


STRAIGHT = (0.1, 0.22, 0.36, 0.5, 0.64, 0.78, 0.9)
