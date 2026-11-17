#!/usr/bin/env python3
# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# svg2hvif: converts the project's SVG icon artwork (artwork/*.svg,
# artwork/deskbar/*.svg) to Haiku Vector Icon Format (HVIF) files. A
# development tool for the Mac or any machine with Python 3; nothing built
# or shipped depends on it.
#
# Usage: tools/svg2hvif.py [-v] <in.svg> <out.hvif>
#        tools/svg2hvif.py [-v] --tree <svg dir> <hvif dir>
#   -v      print styles, paths, shapes, bytes and rounded stroke widths
#   --tree  convert every *.svg under <svg dir>, mirroring subfolders under
#           <hvif dir> (e.g. artwork -> artwork/hvif, skipping <hvif dir>)
# Python 3.9 or later, standard library only. Exit status 0 on success,
# 1 on a conversion error, 2 on a usage error. Output is deterministic.
#
# Supported SVG subset (what the artwork uses), on a viewBox of 0 0 64 64,
# which is HVIF's icon space:
#   elements   path (absolute M L Q A Z, one subpath), circle, ellipse,
#              rect (optional rx), linearGradient / radialGradient with stop
#              (stop-color, stop-opacity; gradientUnits userSpaceOnUse or
#              objectBoundingBox), title, desc, defs, metadata
#   attributes fill, fill-opacity, stroke, stroke-width, stroke-opacity,
#              stroke-linejoin, stroke-linecap, transform (translate,
#              rotate, matrix; strokes only on untransformed elements)
#   colours    #rgb, #rrggbb
# Anything else (filters, groups, relative path commands, focal or
# transformed gradients, other attributes, ...) raises an error instead of
# converting silently wrong.
#
# Conversion notes: fills and strokes become separate shapes, strokes a
# stroke transformer; arcs, circles and quadratic curves become cubic
# control points; opacity is folded into colour alpha. HVIF stroke widths
# are whole icon units, so fractional widths are rounded (reported by -v).
# Identical geometry is stored once; a translated copy reuses the path with
# a shape translation when that cannot move its gradient.
#
# Written from the HVIF layout read by Haiku's icon library
# (src/libs/icon/flat_icon/FlatIconImporter.cpp and FlatIconFormat.cpp,
# gradient ranges from src/libs/icon/IconRenderer.cpp) and the SVG 1.1
# specification (appendix F.6 for arcs). Check results on Haiku with
# tools/hvif-render.sh.

import math, os, re, struct, sys
import xml.etree.ElementTree as ET

NS = "{http://www.w3.org/2000/svg}"

STYLE_SOLID, STYLE_GRADIENT, STYLE_SOLID_NOALPHA, STYLE_GRAY, STYLE_GRAY_NOALPHA = 1, 2, 3, 4, 5
SHAPE_PATH_SOURCE = 10
TRANSFORMER_STROKE = 23
GF_TRANSFORM, GF_NO_ALPHA, GF_GRAYS = 1 << 1, 1 << 2, 1 << 4
PF_CLOSED, PF_NO_CURVES = 1 << 1, 1 << 3
SF_HAS_TRANSFORMERS, SF_TRANSLATION = 1 << 4, 1 << 5
JOIN = {"miter": 0, "round": 2, "bevel": 3}
CAP = {"butt": 0, "square": 1, "round": 2}
KAPPA = 0.5522847498

# ------------------------------------------------------------ affine helpers
# matrices are (sx, shy, shx, sy, tx, ty) like agg::trans_affine
I = (1, 0, 0, 1, 0, 0)
def mul(a, b):  # a after b
    return (a[0]*b[0] + a[2]*b[1], a[1]*b[0] + a[3]*b[1],
            a[0]*b[2] + a[2]*b[3], a[1]*b[2] + a[3]*b[3],
            a[0]*b[4] + a[2]*b[5] + a[4], a[1]*b[4] + a[3]*b[5] + a[5])
def apply(m, p):
    return (m[0]*p[0] + m[2]*p[1] + m[4], m[1]*p[0] + m[3]*p[1] + m[5])

def parse_transform(s):
    m = I
    if not s:
        return m
    for name, args in re.findall(r"(\w+)\s*\(([^)]*)\)", s):
        a = [float(v) for v in re.split(r"[\s,]+", args.strip())]
        if name == "translate":
            t = (1, 0, 0, 1, a[0], a[1] if len(a) > 1 else 0)
        elif name == "rotate":
            r = math.radians(a[0]); c, s_ = math.cos(r), math.sin(r)
            t = (c, s_, -s_, c, 0, 0)
            if len(a) == 3:
                t = mul((1, 0, 0, 1, a[1], a[2]), mul(t, (1, 0, 0, 1, -a[1], -a[2])))
        elif name == "matrix":
            t = tuple(a)
        else:
            raise ValueError("unsupported transform " + name)
        m = mul(m, t)
    return m

# ------------------------------------------------------------ colours
def parse_color(s):
    s = s.strip()
    if s.startswith("#") and len(s) == 4:
        return tuple(int(c*2, 16) for c in s[1:])
    if s.startswith("#") and len(s) == 7:
        return tuple(int(s[i:i+2], 16) for i in (1, 3, 5))
    raise ValueError("unsupported colour " + s)

# ------------------------------------------------------------ geometry
class Path:
    """List of nodes [p, cin, cout]; HVIF stores point, in, out per node."""
    def __init__(self):
        self.nodes, self.closed = [], False
    def move(self, p):
        if self.nodes:
            raise ValueError("multiple subpaths are not supported")
        self.nodes.append([p, p, p])
    def line(self, p):
        self.nodes.append([p, p, p])
    def cubic(self, c1, c2, p):
        self.nodes[-1][2] = c1
        self.nodes.append([p, c2, p])
    def close(self):
        n = self.nodes
        if len(n) > 1 and abs(n[-1][0][0] - n[0][0][0]) < 1e-6 and abs(n[-1][0][1] - n[0][0][1]) < 1e-6:
            n[0][1] = n[-1][1]
            n.pop()
        self.closed = True
    def transformed(self, m):
        q = Path(); q.closed = self.closed
        q.nodes = [[apply(m, a), apply(m, b), apply(m, c)] for a, b, c in self.nodes]
        return q
    def has_curves(self):
        return any(n[1] != n[0] or n[2] != n[0] for n in self.nodes)

def arc_to_cubics(p0, rx, ry, phi, large, sweep, p1):
    """SVG endpoint arc -> list of (c1, c2, p) (SVG spec F.6)."""
    if rx == 0 or ry == 0:
        return [(p0, p1, p1)]
    cp, sp = math.cos(math.radians(phi)), math.sin(math.radians(phi))
    dx, dy = (p0[0]-p1[0])/2, (p0[1]-p1[1])/2
    x1, y1 = cp*dx + sp*dy, -sp*dx + cp*dy
    rx, ry = abs(rx), abs(ry)
    lam = x1*x1/(rx*rx) + y1*y1/(ry*ry)
    if lam > 1:
        rx *= math.sqrt(lam); ry *= math.sqrt(lam)
    num = rx*rx*ry*ry - rx*rx*y1*y1 - ry*ry*x1*x1
    den = rx*rx*y1*y1 + ry*ry*x1*x1
    co = math.sqrt(max(0, num/den)) * (-1 if large == sweep else 1)
    cxp, cyp = co*rx*y1/ry, -co*ry*x1/rx
    cx = cp*cxp - sp*cyp + (p0[0]+p1[0])/2
    cy = sp*cxp + cp*cyp + (p0[1]+p1[1])/2
    def ang(u, v):
        a = math.atan2(u[0]*v[1]-u[1]*v[0], u[0]*v[0]+u[1]*v[1])
        return a
    t1 = ang((1, 0), ((x1-cxp)/rx, (y1-cyp)/ry))
    dt = ang(((x1-cxp)/rx, (y1-cyp)/ry), ((-x1-cxp)/rx, (-y1-cyp)/ry))
    if not sweep and dt > 0: dt -= 2*math.pi
    if sweep and dt < 0: dt += 2*math.pi
    n = max(1, math.ceil(abs(dt)/(math.pi/2) - 1e-9))
    d = dt/n
    k = 4/3*math.tan(d/4)
    out = []
    def pt(t):
        return (cx + rx*math.cos(t)*cp - ry*math.sin(t)*sp, cy + rx*math.cos(t)*sp + ry*math.sin(t)*cp)
    def der(t):
        return (-rx*math.sin(t)*cp - ry*math.cos(t)*sp, -rx*math.sin(t)*sp + ry*math.cos(t)*cp)
    t = t1
    for i in range(n):
        a, b = pt(t), pt(t+d)
        da, db = der(t), der(t+d)
        c1 = (a[0] + k*da[0], a[1] + k*da[1])
        c2 = (b[0] - k*db[0], b[1] - k*db[1])
        out.append((c1, c2, p1 if i == n-1 else b))
        t += d
    return out

def parse_d(d):
    toks = re.findall(r"[MLQAZmlqaz]|-?\d*\.?\d+(?:e-?\d+)?", d)
    path, i, cur, cmd = Path(), 0, None, None
    def num():
        nonlocal i
        v = float(toks[i]); i += 1; return v
    while i < len(toks):
        if toks[i].isalpha():
            cmd = toks[i]; i += 1
            if cmd.islower():
                raise ValueError("relative path commands are not supported")
        if cmd == "M":
            cur = (num(), num()); path.move(cur); cmd = "L"
        elif cmd == "L":
            cur = (num(), num()); path.line(cur)
        elif cmd == "Q":
            q, p = (num(), num()), (num(), num())
            c1 = (cur[0] + 2/3*(q[0]-cur[0]), cur[1] + 2/3*(q[1]-cur[1]))
            c2 = (p[0] + 2/3*(q[0]-p[0]), p[1] + 2/3*(q[1]-p[1]))
            path.cubic(c1, c2, p); cur = p
        elif cmd == "A":
            rx, ry, phi, large, sweep = num(), num(), num(), int(num()), int(num())
            p = (num(), num())
            for c1, c2, q in arc_to_cubics(cur, rx, ry, phi, large, sweep, p):
                path.cubic(c1, c2, q)
            cur = p
        elif cmd == "Z":
            path.close()
        else:
            raise ValueError("unsupported path command " + str(cmd))
    return path

def ellipse_path(cx, cy, rx, ry):
    p = Path()
    pts = [(cx + rx, cy), (cx, cy + ry), (cx - rx, cy), (cx, cy - ry)]
    p.move(pts[0])
    for i in range(4):
        a, b = pts[i], pts[(i+1) % 4]
        # tangents: quarter ellipse going clockwise in screen space (y down)
        ta = ((a[1]-cy)/ry*-rx, (a[0]-cx)/rx*ry)
        tb = ((b[1]-cy)/ry*-rx, (b[0]-cx)/rx*ry)
        c1 = (a[0] + KAPPA*ta[0], a[1] + KAPPA*ta[1])
        c2 = (b[0] - KAPPA*tb[0], b[1] - KAPPA*tb[1])
        p.cubic(c1, c2, b)
    p.close()
    return p

def rect_path(x, y, w, h, rx):
    rx = min(rx, w/2, h/2)
    p = Path()
    if rx <= 0:
        p.move((x, y)); p.line((x+w, y)); p.line((x+w, y+h)); p.line((x, y+h)); p.close()
        return p
    k = KAPPA*rx
    p.move((x+rx, y))
    p.line((x+w-rx, y)); p.cubic((x+w-rx+k, y), (x+w, y+rx-k), (x+w, y+rx))
    p.line((x+w, y+h-rx)); p.cubic((x+w, y+h-rx+k), (x+w-rx+k, y+h), (x+w-rx, y+h))
    p.line((x+rx, y+h)); p.cubic((x+rx-k, y+h), (x, y+h-rx+k), (x, y+h-rx))
    p.line((x, y+rx)); p.cubic((x, y+rx-k), (x+rx-k, y), (x+rx, y))
    p.close()
    return p

def bbox(path):
    xs = [n[0][0] for n in path.nodes]; ys = [n[0][1] for n in path.nodes]
    return min(xs), min(ys), max(xs) - min(xs), max(ys) - min(ys)

# ------------------------------------------------------------ binary writer
class Buf:
    def __init__(self): self.b = bytearray()
    def u8(self, v):
        if not 0 <= v <= 255: raise ValueError(f"u8 out of range: {v}")
        self.b.append(v)
    def coord(self, c):
        c = max(-128.0, min(192.0, c))
        r = round(c)
        if abs(c - r) < 0.005 and -32 <= r <= 95:
            self.u8(int(r) + 32)
        else:
            v = int(round((c + 128.0) * 102.0)) | 0x8000
            self.u8(v >> 8); self.u8(v & 0xff)
    def f24(self, f):
        if f == 0:
            self.b += b"\0\0\0"; return
        i = struct.unpack("<I", struct.pack("<f", f))[0]
        sign, exp, man = i >> 31, ((i >> 23) & 0xff) - 127, i & 0x7fffff
        if exp >= 32 or exp < -32:
            self.b += b"\0\0\0"; return
        v = (sign << 23) | ((exp + 32) << 17) | (man >> 6)
        self.b += bytes(((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff))

# ------------------------------------------------------------ conversion
def convert(svg_file, verbose=False):
    root = ET.parse(svg_file).getroot()
    if root.get("viewBox", "0 0 64 64").split() != ["0", "0", "64", "64"]:
        raise ValueError("viewBox must be 0 0 64 64")
    grads = {}
    for g in root.iter():
        tag = g.tag.replace(NS, "")
        if tag in ("linearGradient", "radialGradient"):
            stops = []
            for s in g.findall(NS + "stop"):
                rgb = parse_color(s.get("stop-color"))
                a = float(s.get("stop-opacity", "1"))
                stops.append((float(s.get("offset")), rgb, a))
            grads[g.get("id")] = (tag, dict(g.attrib), stops)

    styles, style_index = [], {}
    paths, path_index = [], {}
    shapes = []
    approximations = []

    def add_style(key, data):
        if key not in style_index:
            style_index[key] = len(styles); styles.append(data)
        return style_index[key]

    def gradient_matrix(attrs, kind, geom, elem_m):
        units = attrs.get("gradientUnits", "objectBoundingBox")
        if "gradientTransform" in attrs:
            raise ValueError("gradientTransform not supported")
        def f(k, d):
            v = attrs.get(k, d)
            return float(v[:-1])/100 if v.endswith("%") else float(v)
        if kind == "linearGradient":
            x1, y1, x2, y2 = f("x1", "0"), f("y1", "0"), f("x2", "1"), f("y2", "0")
            ux, uy = (x2-x1)/128, (y2-y1)/128
            g = (ux, uy, -uy, ux, (x1+x2)/2, (y1+y2)/2)
        else:
            if "fx" in attrs or "fy" in attrs:
                raise ValueError("focal radial gradients not supported")
            cx, cy, r = f("cx", "0.5"), f("cy", "0.5"), f("r", "0.5")
            g = (r/64, 0, 0, r/64, cx, cy)
        if units == "objectBoundingBox":
            x, y, w, h = bbox(geom)
            g = mul((w, 0, 0, h, x, y), g)
        return mul(elem_m, g)

    def paint_style(paint, opacity, geom, elem_m):
        """Returns (style index, gradient matrix or None)."""
        m = re.match(r"url\(#([^)]+)\)", paint)
        if not m:
            rgb = parse_color(paint)
            a = int(round(255*opacity))
            return add_style(("solid", rgb, a), ("solid", rgb, a)), None
        kind, attrs, stops = grads[m.group(1)]
        gm = gradient_matrix(attrs, kind, geom, elem_m)
        st = tuple((int(round(o*255)), rgb, int(round(255*a*opacity))) for o, rgb, a in stops)
        typ = 0 if kind == "linearGradient" else 1
        gmr = tuple(round(v, 4) for v in gm)
        return add_style(("grad", typ, gmr, st), ("grad", typ, gm, st)), (typ, gm)

    def add_path(p, gradient_m):
        """Share identical geometry; reuse a translated copy through the
        shape's translation when that cannot shift the gradient visibly."""
        nodes = p.nodes
        o = nodes[0][0]
        rel = tuple((round(a[0]-o[0], 3), round(a[1]-o[1], 3), round(b[0]-o[0], 3), round(b[1]-o[1], 3),
                     round(c[0]-o[0], 3), round(c[1]-o[1], 3)) for a, b, c in nodes)
        key = (rel, p.closed)
        if key in path_index:
            idx, origin = path_index[key]
            t = (o[0]-origin[0], o[1]-origin[1])
            if abs(t[0]) < 1e-4 and abs(t[1]) < 1e-4:
                return idx, None
            # a linear gradient varies only along (sx, shy); a shift across it is invisible
            ok = gradient_m is None or (gradient_m[0] == 0 and abs(gradient_m[1][0]*t[0] + gradient_m[1][1]*t[1]) < 1e-6)
            if ok:
                return idx, t
        idx = len(paths)
        paths.append(p)
        path_index.setdefault(key, (idx, o))
        return idx, None

    for el in root:
        tag = el.tag.replace(NS, "")
        if tag in ("title", "defs", "desc", "metadata"):
            continue
        a = el.attrib
        m = parse_transform(a.get("transform"))
        if tag == "path":
            geom = parse_d(a["d"])
        elif tag == "circle":
            r = float(a["r"]); geom = ellipse_path(float(a["cx"]), float(a["cy"]), r, r)
        elif tag == "ellipse":
            geom = ellipse_path(float(a["cx"]), float(a["cy"]), float(a["rx"]), float(a["ry"]))
        elif tag == "rect":
            geom = rect_path(float(a.get("x", 0)), float(a.get("y", 0)), float(a["width"]), float(a["height"]),
                             float(a.get("rx", a.get("ry", 0))))
        else:
            raise ValueError("unsupported element " + tag)
        for k in a:
            if k not in ("d", "cx", "cy", "r", "rx", "ry", "x", "y", "width", "height", "transform", "fill",
                         "fill-opacity", "stroke", "stroke-width", "stroke-opacity", "stroke-linejoin",
                         "stroke-linecap"):
                raise ValueError("unsupported attribute " + k)
        world = geom.transformed(m)
        fill = a.get("fill", "#000000")
        if fill != "none" and len(world.nodes) >= 3:
            si, gm = paint_style(fill, float(a.get("fill-opacity", "1")), geom, m)
            pi, t = add_path(world, gm)
            shapes.append((si, pi, t, None))
        stroke = a.get("stroke", "none")
        if stroke != "none":
            w = float(a.get("stroke-width", "1"))
            if m[:4] != (1, 0, 0, 1):
                raise ValueError("stroked element with a non-translation transform")
            wi = int(math.floor(w + 0.5))
            if abs(wi - w) > 1e-6:
                approximations.append(w)
            si, gm = paint_style(stroke, float(a.get("stroke-opacity", "1")), geom, m)
            pi, t = add_path(world, gm)
            opts = JOIN[a.get("stroke-linejoin", "miter")] | (CAP[a.get("stroke-linecap", "butt")] << 4)
            shapes.append((si, pi, t, (max(1, wi), opts)))

    if len(styles) > 255 or len(paths) > 255 or len(shapes) > 255:
        raise ValueError("HVIF limits exceeded")

    out = Buf()
    out.b += b"ncif"
    out.u8(len(styles))
    for s in styles:
        if s[0] == "solid":
            rgb, al = s[1], s[2]
            gray = rgb[0] == rgb[1] == rgb[2]
            if al == 255:
                if gray: out.u8(STYLE_GRAY_NOALPHA); out.u8(rgb[0])
                else: out.u8(STYLE_SOLID_NOALPHA); [out.u8(c) for c in rgb]
            else:
                if gray: out.u8(STYLE_GRAY); out.u8(rgb[0]); out.u8(al)
                else: out.u8(STYLE_SOLID); [out.u8(c) for c in rgb]; out.u8(al)
        else:
            _, typ, gm, stops = s
            noalpha = all(al == 255 for _, _, al in stops)
            gray = all(rgb[0] == rgb[1] == rgb[2] for _, rgb, _ in stops)
            flags = GF_TRANSFORM | (GF_NO_ALPHA if noalpha else 0) | (GF_GRAYS if gray else 0)
            out.u8(STYLE_GRADIENT); out.u8(typ); out.u8(flags); out.u8(len(stops))
            for v in gm:
                out.f24(v)
            for off, rgb, al in stops:
                out.u8(off)
                cols = [rgb[0]] if gray else list(rgb)
                if not noalpha: cols.append(al)
                for c in cols: out.u8(c)
    out.u8(len(paths))
    for p in paths:
        if len(p.nodes) > 255:
            raise ValueError("too many points in a path")
        curves = p.has_curves()
        out.u8((PF_CLOSED if p.closed else 0) | (0 if curves else PF_NO_CURVES))
        out.u8(len(p.nodes))
        for pt, cin, cout in p.nodes:
            for q in ((pt,) if not curves else (pt, cin, cout)):
                out.coord(q[0]); out.coord(q[1])
    out.u8(len(shapes))
    for si, pi, t, stroke in shapes:
        out.u8(SHAPE_PATH_SOURCE); out.u8(si); out.u8(1); out.u8(pi)
        flags = (SF_TRANSLATION if t else 0) | (SF_HAS_TRANSFORMERS if stroke else 0)
        out.u8(flags)
        if t:
            out.coord(t[0]); out.coord(t[1])
        if stroke:
            out.u8(1); out.u8(TRANSFORMER_STROKE); out.u8(stroke[0] + 128); out.u8(stroke[1]); out.u8(4)
    if verbose:
        print(f"{svg_file}: {len(styles)} styles, {len(paths)} paths, {len(shapes)} shapes, "
              f"{len(out.b)} bytes; stroke widths rounded: {sorted(set(approximations))}")
    return bytes(out.b)

def usage():
    sys.stderr.write("usage: svg2hvif.py [-v] <in.svg> <out.hvif>\n"
                     "       svg2hvif.py [-v] --tree <svg dir> <hvif dir>\n")
    sys.exit(2)


def convert_file(src, dst, verbose):
    data = convert(src, verbose)
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    with open(dst, "wb") as f:
        f.write(data)


def main(argv):
    verbose = "-v" in argv
    args = [a for a in argv if a != "-v"]
    tree = "--tree" in args
    args = [a for a in args if a != "--tree"]
    if len(args) != 2 or any(a.startswith("-") for a in args):
        usage()
    try:
        if not tree:
            convert_file(args[0], args[1], verbose)
            return 0
        src_root, dst_root = os.path.abspath(args[0]), os.path.abspath(args[1])
        count = 0
        for dirpath, dirnames, filenames in os.walk(src_root):
            dirnames[:] = sorted(d for d in dirnames
                                 if os.path.abspath(os.path.join(dirpath, d)) != dst_root)
            for name in sorted(filenames):
                if name.endswith(".svg"):
                    rel = os.path.relpath(os.path.join(dirpath, name), src_root)
                    convert_file(os.path.join(src_root, rel),
                                 os.path.join(dst_root, rel[:-4] + ".hvif"), verbose)
                    count += 1
        if count == 0:
            sys.stderr.write(f"svg2hvif: no .svg files under {args[0]}\n")
            return 1
        return 0
    except (ValueError, KeyError, OSError, ET.ParseError) as e:
        sys.stderr.write(f"svg2hvif: {e}\n")
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
