"""Converts the Lucide SVG icons in res/icons into src/icons_gen.h.

Every element (path, rect, circle, ellipse, line, polyline, polygon) is normalised
to absolute M / L / C / Z commands (arcs become cubic Beziers), so the C side only
needs a tiny parser."""
import os, re, glob, math
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
K = 0.5522847498

def fmt(v):
    s = f"{v:.3f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s

def arc_to_beziers(x1, y1, rx, ry, phi, fa, fs, x2, y2):
    if rx == 0 or ry == 0:
        return [("L", x2, y2)]
    phi = math.radians(phi); c, s = math.cos(phi), math.sin(phi)
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    x1p, y1p = c * dx + s * dy, -s * dx + c * dy
    rx, ry = abs(rx), abs(ry)
    lam = x1p * x1p / (rx * rx) + y1p * y1p / (ry * ry)
    if lam > 1: rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx*rx*ry*ry - rx*rx*y1p*y1p - ry*ry*x1p*x1p
    den = rx*rx*y1p*y1p + ry*ry*x1p*x1p
    co = math.sqrt(max(0, num / den)) if den else 0
    if fa == fs: co = -co
    cxp, cyp = co * rx * y1p / ry, -co * ry * x1p / rx
    cx, cy = c * cxp - s * cyp + (x1 + x2) / 2, s * cxp + c * cyp + (y1 + y2) / 2
    def ang(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy); return a
    t1 = ang(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry)
    dt = ang((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry)
    if not fs and dt > 0: dt -= 2 * math.pi
    elif fs and dt < 0: dt += 2 * math.pi
    n = max(1, int(math.ceil(abs(dt) / (math.pi / 2) - 1e-9)))
    seg = dt / n; out = []
    for i in range(n):
        a1, a2 = t1 + i * seg, t1 + (i + 1) * seg
        al = 4 / 3 * math.tan((a2 - a1) / 4)
        p = lambda a: (cx + rx * math.cos(a) * c - ry * math.sin(a) * s, cy + rx * math.cos(a) * s + ry * math.sin(a) * c)
        d = lambda a: (-rx * math.sin(a) * c - ry * math.cos(a) * s, -rx * math.sin(a) * s + ry * math.cos(a) * c)
        P1, P2 = p(a1), p(a2); D1, D2 = d(a1), d(a2)
        out.append(("C", P1[0] + al * D1[0], P1[1] + al * D1[1], P2[0] - al * D2[0], P2[1] - al * D2[1], P2[0], P2[1]))
    return out

def parse_path(d):
    toks = re.findall(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?", d)
    out = []; i = 0; cx = cy = sx = sy = 0; cmd = None; lc = None
    def nums(n):
        nonlocal i
        v = [float(t) for t in toks[i:i + n]]; i += n; return v
    while i < len(toks):
        if re.match(r"[A-Za-z]", toks[i]): cmd = toks[i]; i += 1
        rel = cmd.islower(); C = cmd.upper()
        if C == "Z":
            out.append(("Z",)); cx, cy = sx, sy; lc = None; continue
        if C == "M":
            x, y = nums(2)
            if rel: x += cx; y += cy
            out.append(("M", x, y)); cx, cy, sx, sy = x, y, x, y
            cmd = "l" if rel else "L"; lc = None
        elif C == "L":
            x, y = nums(2)
            if rel: x += cx; y += cy
            out.append(("L", x, y)); cx, cy = x, y; lc = None
        elif C == "H":
            (x,) = nums(1); x = x + cx if rel else x
            out.append(("L", x, cy)); cx = x; lc = None
        elif C == "V":
            (y,) = nums(1); y = y + cy if rel else y
            out.append(("L", cx, y)); cy = y; lc = None
        elif C in "CS":
            if C == "C":
                x1, y1, x2, y2, x, y = nums(6)
                if rel: x1 += cx; y1 += cy; x2 += cx; y2 += cy; x += cx; y += cy
            else:
                x2, y2, x, y = nums(4)
                if rel: x2 += cx; y2 += cy; x += cx; y += cy
                x1, y1 = (2 * cx - lc[0], 2 * cy - lc[1]) if lc else (cx, cy)
            out.append(("C", x1, y1, x2, y2, x, y)); lc = (x2, y2); cx, cy = x, y
        elif C in "QT":
            if C == "Q":
                qx, qy, x, y = nums(4)
                if rel: qx += cx; qy += cy; x += cx; y += cy
            else:
                x, y = nums(2)
                if rel: x += cx; y += cy
                qx, qy = (2 * cx - lc[0], 2 * cy - lc[1]) if lc else (cx, cy)
            out.append(("C", cx + 2 / 3 * (qx - cx), cy + 2 / 3 * (qy - cy), x + 2 / 3 * (qx - x), y + 2 / 3 * (qy - y), x, y))
            lc = (qx, qy); cx, cy = x, y
        elif C == "A":
            rx, ry, phi, fa, fs, x, y = nums(7)
            if rel: x += cx; y += cy
            out += arc_to_beziers(cx, cy, rx, ry, phi, int(fa), int(fs), x, y); cx, cy = x, y; lc = None
    return out

def attrs(tag):
    return {k: v for k, v in re.findall(r'([\w-]+)="([^"]*)"', tag)}

def rect(a):
    x, y, w, h = (float(a.get(k, 0)) for k in ("x", "y", "width", "height"))
    rx = float(a.get("rx", a.get("ry", 0))); ry = float(a.get("ry", rx))
    rx, ry = min(rx, w / 2), min(ry, h / 2)
    if not rx:
        return [("M", x, y), ("L", x + w, y), ("L", x + w, y + h), ("L", x, y + h), ("Z",)]
    kx, ky = rx * K, ry * K
    return [("M", x + rx, y), ("L", x + w - rx, y), ("C", x + w - rx + kx, y, x + w, y + ry - ky, x + w, y + ry),
            ("L", x + w, y + h - ry), ("C", x + w, y + h - ry + ky, x + w - rx + kx, y + h, x + w - rx, y + h),
            ("L", x + rx, y + h), ("C", x + rx - kx, y + h, x, y + h - ry + ky, x, y + h - ry),
            ("L", x, y + ry), ("C", x, y + ry - ky, x + rx - kx, y, x + rx, y), ("Z",)]

def ellipse(cx, cy, rx, ry):
    kx, ky = rx * K, ry * K
    return [("M", cx + rx, cy), ("C", cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry),
            ("C", cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy), ("C", cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry),
            ("C", cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy), ("Z",)]

def element(tag, a):
    if tag == "path": return parse_path(a["d"])
    if tag == "rect": return rect(a)
    if tag == "circle": r = float(a["r"]); return ellipse(float(a["cx"]), float(a["cy"]), r, r)
    if tag == "ellipse": return ellipse(float(a["cx"]), float(a["cy"]), float(a["rx"]), float(a["ry"]))
    if tag == "line": return [("M", float(a["x1"]), float(a["y1"])), ("L", float(a["x2"]), float(a["y2"]))]
    if tag in ("polyline", "polygon"):
        p = [float(v) for v in re.findall(r"[-+]?(?:\d+\.?\d*|\.\d+)", a["points"])]
        out = [("M", p[0], p[1])] + [("L", p[i], p[i + 1]) for i in range(2, len(p), 2)]
        return out + ([("Z",)] if tag == "polygon" else [])
    raise SystemExit("unsupported element " + tag)

icons = []
for f in sorted(glob.glob(os.path.join(ROOT, "res", "icons", "*.svg"))):
    name = os.path.splitext(os.path.basename(f))[0]
    svg = open(f, encoding="utf-8").read()
    cmds = []
    for tag, body in re.findall(r"<(path|rect|circle|ellipse|line|polyline|polygon)\b([^>]*)/?>", svg):
        cmds += element(tag, attrs(body))
    d = " ".join(c[0] + " ".join(fmt(v) for v in c[1:]) for c in cmds)
    icons.append((name, d))

out = ["/* Generated by tools/gen_icons.py from Lucide icons (ISC license, see res/icons/LICENSE).",
       " * Paths are normalised to absolute M/L/C/Z. */",
       "#ifndef STD_ICONS_GEN_H", "#define STD_ICONS_GEN_H", "enum {"]
out += [f"    IC_{n.upper().replace('-', '_')}," for n, _ in icons]
out += ["    IC_COUNT", "};", "#ifdef STD_ICONS_IMPL", "static const char *const ICON_PATHS[IC_COUNT] = {"]
out += [f'    "{d}", /* {n} */' for n, d in icons]
out += ["};", "#endif", "#endif", ""]
open(os.path.join(ROOT, "src", "icons_gen.h"), "w").write("\n".join(out))
print(len(icons), "icons")
