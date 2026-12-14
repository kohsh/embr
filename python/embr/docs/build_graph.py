"""The drawing and checking engine behind a repository's build graph: an
orthogonal schematic of CMake targets (boxes in zones) and their links
(nets of PUBLIC, INTERFACE, PRIVATE and unit-test wires), checked for
overlaps and shared tracks, with line jumps where wires cross.

A repository keeps its layout (the boxes, the nets and the tier bands) in
its own script and hands them to validate_geometry() and render_svg() with
a Canvas.
"""

from __future__ import annotations

import collections
import html
from dataclasses import dataclass, field

# Link kinds: key -> (color, dash style, width, opacity, legend label).
DEFAULT_LINK_STYLES: dict[str, tuple[str, str, float, float, str]] = {
    "public": ("#38bdf8", "solid", 2.4, 1.0, "PUBLIC — headers &amp; link interface propagate upstream"),
    "interface": ("#f59e0b", "dotted", 2.4, 1.0, "INTERFACE — header contract / black-box runtime I/O"),
    "private": ("#f472b6", "dashed", 2.2, 1.0, "PRIVATE — internal impl link (stops inside target)"),
    "unit_test": ("#a78bfa", "unit_dash", 1.7, 0.68, "PRIVATE (unit test) — linked by the unit tests"),
}


@dataclass
class Canvas:
    """The page: its size, the tier sidebar's width, the titles and the legend."""

    width: int
    height: int
    sidebar_w: int
    title: str  # SVG text: escape & as &amp;
    subtitle: str
    aria_label: str
    link_styles: dict[str, tuple[str, str, float, float, str]] = field(
        default_factory=lambda: dict(DEFAULT_LINK_STYLES)
    )
    # (x, link kind) and (x, color, label) for the legend bar
    legend_links: list[tuple[int, str]] = field(
        default_factory=lambda: [(130, "public"), (580, "interface"), (1065, "private"), (1515, "unit_test")]
    )
    jump_legend_x: int = 1970
    zone_legend: list[tuple[int, str, str]] = field(default_factory=list)


@dataclass
class Box:
    id: str
    x: int
    y: int
    w: int
    h: int
    title: str
    subtitle: str = ""
    meta: str = ""
    zone: str = "shared"  # external | firmware | shared | host | host_exe | test
    dashed: bool = False

    @property
    def cx(self) -> int:
        return self.x + self.w // 2

    @property
    def cy(self) -> int:
        return self.y + self.h // 2

    @property
    def top(self) -> int:
        return self.y

    @property
    def bottom(self) -> int:
        return self.y + self.h

    @property
    def left(self) -> int:
        return self.x

    @property
    def right(self) -> int:
        return self.x + self.w

    def port_top(self, offset: int = 0) -> tuple[int, int]:
        return (self.cx + offset, self.top)

    def port_bottom(self, offset: int = 0) -> tuple[int, int]:
        return (self.cx + offset, self.bottom)


@dataclass
class Net:
    id: str
    kind: str  # "public" | "interface" | "private" | "unit_test"
    color: str
    style: str
    width: float
    opacity: float = 1.0
    segments: list[tuple[int, int, int, int]] = field(default_factory=list)
    up_arrows: list[tuple[int, int]] = field(default_factory=list)
    left_arrows: list[tuple[int, int]] = field(default_factory=list)
    right_arrows: list[tuple[int, int]] = field(default_factory=list)
    dots: list[tuple[int, int]] = field(default_factory=list)

    def add_seg(self, x1: int, y1: int, x2: int, y2: int) -> None:
        if x1 == x2 and y1 == y2:
            return
        if x1 != x2 and y1 != y2:
            raise ValueError(f"Net {self.id}: non-orthogonal segment {(x1, y1)} -> {(x2, y2)}")
        self.segments.append((x1, y1, x2, y2))

    def connect_up(
        self,
        src: tuple[int, int],
        dst: tuple[int, int],
        bus_y: int | None = None,
        with_arrow: bool = True,
    ) -> None:
        sx, sy = src
        dx, dy = dst
        if sx == dx:
            self.add_seg(sx, sy, dx, dy)
        else:
            if bus_y is None:
                bus_y = (sy + dy) // 2
            self.add_seg(sx, sy, sx, bus_y)
            self.add_seg(sx, bus_y, dx, bus_y)
            self.add_seg(dx, bus_y, dx, dy)
        if with_arrow:
            self.up_arrows.append((dx, dy))

    def route_trunk_up(
        self,
        src: tuple[int, int],
        gutter_x: int,
        bot_y: int,
        top_y: int,
        dst: tuple[int, int],
        with_arrow: bool = True,
    ) -> None:
        sx, sy = src
        dx, dy = dst
        if sx != gutter_x:
            self.add_seg(sx, sy, sx, bot_y)
            self.add_seg(sx, bot_y, gutter_x, bot_y)
            self.add_seg(gutter_x, bot_y, gutter_x, top_y)
        else:
            self.add_seg(sx, sy, gutter_x, top_y)
        if gutter_x != dx:
            self.add_seg(gutter_x, top_y, dx, top_y)
            self.add_seg(dx, top_y, dx, dy)
        else:
            self.add_seg(gutter_x, top_y, dx, dy)
        if with_arrow:
            self.up_arrows.append((dx, dy))


ZONE_COLORS = {
    "external": ("#161b22", "#6e7681", "#334155", "#cbd5e1"),
    "firmware": ("#1f1221", "#db2777", "#831843", "#fbcfe8"),
    "shared": ("#1c1917", "#d97706", "#78350f", "#fde68a"),
    "host": ("#0f1b2e", "#2563eb", "#1e3a8a", "#bfdbfe"),
    "host_exe": ("#132238", "#38bdf8", "#0369a1", "#e0f2fe"),
    "test": ("#181326", "#9333ea", "#581c87", "#e9d5ff"),
}


def pill_width(meta: str) -> int:
    return max(58, int(len(meta) * 6.4) + 14)


def pill_width(meta: str) -> int:
    return max(58, int(len(meta) * 6.4) + 14)


def validate_geometry(canvas: Canvas, boxes: list[Box], nets: list[Net]) -> None:
    """Raises RuntimeError on a broken rule: a wire style off the legend,
    overlapping boxes, text that doesn't fit, a wire through a box or the
    sidebar, or two nets sharing a track."""
    SIDEBAR_W = canvas.sidebar_w
    LINK_STYLES = canvas.link_styles
    # 1. Strict 4-link-type legend invariant
    allowed_styles = {
        k: (col, st, op) for k, (col, st, _, op, _) in LINK_STYLES.items()
    }
    for net in nets:
        if net.kind not in allowed_styles:
            raise RuntimeError(f"Net {net.id}: invalid kind '{net.kind}' not in {list(allowed_styles)}")
        if (net.color, net.style, net.opacity) != allowed_styles[net.kind]:
            raise RuntimeError(
                f"Net {net.id}: style {(net.color, net.style, net.opacity)} mismatches LINK_STYLES[{net.kind}]"
            )

    # 2. No box overlaps or sidebar infringement
    for i, a in enumerate(boxes):
        for b in boxes[i + 1 :]:
            if a.left < b.right and a.right > b.left and a.top < b.bottom and a.bottom > b.top:
                raise RuntimeError(f"Box overlap: {a.id} and {b.id}")
        if a.left <= SIDEBAR_W:
            raise RuntimeError(f"Box {a.id} infringes left tier sidebar (x={a.left} <= {SIDEBAR_W})")

    # 3. Text fit checks (title + subtitle)
    for b in boxes:
        if b.meta:
            title_need = len(b.title) * 8.2 + 20
            if title_need > b.w:
                raise RuntimeError(f"Box {b.id} too narrow ({b.w}px) for title '{b.title}' (~{title_need:.0f}px)")
        if b.subtitle:
            sub_need = len(b.subtitle) * 5.9 + 16
            if sub_need > b.w:
                raise RuntimeError(f"Box {b.id} too narrow ({b.w}px) for subtitle '{b.subtitle}' (~{sub_need:.0f}px)")

    # 4. No wire enters sidebar or cuts through boxes
    pad = 2
    for net in nets:
        for (x1, y1, x2, y2) in net.segments:
            hx1, hx2 = min(x1, x2), max(x1, x2)
            hy1, hy2 = min(y1, y2), max(y1, y2)
            if hx1 <= SIDEBAR_W or hx2 <= SIDEBAR_W:
                raise RuntimeError(f"Wire {net.id} enters sidebar ({hx1}..{hx2} <= {SIDEBAR_W})")
            for box in boxes:
                if hy1 == hy2:
                    if (box.top + pad) < hy1 < (box.bottom - pad) and hx2 > (box.left + pad) and hx1 < (box.right - pad):
                        raise RuntimeError(f"Horizontal segment {net.id} ({hx1}..{hx2}, y={hy1}) cuts through box {box.id}")
                else:
                    if (box.left + pad) < hx1 < (box.right - pad) and hy2 > (box.top + pad) and hy1 < (box.bottom - pad):
                        raise RuntimeError(f"Vertical segment {net.id} (x={hx1}, {hy1}..{hy2}) cuts through box {box.id}")

    # 5. No horizontal track or vertical gutter overlap across distinct nets
    for i, na in enumerate(nets):
        for nb in nets[i + 1 :]:
            for (ax1, ay1, ax2, ay2) in na.segments:
                ahx1, ahx2 = min(ax1, ax2), max(ax1, ax2)
                ahy1, ahy2 = min(ay1, ay2), max(ay1, ay2)
                for (bx1, by1, bx2, by2) in nb.segments:
                    bhx1, bhx2 = min(bx1, bx2), max(bx1, bx2)
                    bhy1, bhy2 = min(by1, by2), max(by1, by2)
                    if ahy1 == ahy2 and bhy1 == bhy2 and abs(ahy1 - bhy1) < 6:
                        if ahx1 < bhx2 and bhx1 < ahx2:
                            raise RuntimeError(f"Horizontal track collision: {na.id} (y={ahy1}) and {nb.id} (y={bhy1})")
                    if ahx1 == ahx2 and bhx1 == bhx2 and abs(ahx1 - bhx1) < 6:
                        if ahy1 < bhy2 and bhy1 < ahy2:
                            raise RuntimeError(f"Vertical gutter collision: {na.id} (x={ahx1}) and {nb.id} (x={bhx1})")


def compute_crossings(nets: list[Net]) -> dict[tuple[str, int], list[int]]:
    crossings: dict[tuple[str, int], list[int]] = collections.defaultdict(list)
    v_segs: list[tuple[str, int, int, int]] = []
    for net in nets:
        for (x1, y1, x2, y2) in net.segments:
            if x1 == x2:
                v_segs.append((net.id, x1, min(y1, y2), max(y1, y2)))

    for net in nets:
        for idx, (x1, y1, x2, y2) in enumerate(net.segments):
            if y1 != y2:
                continue
            hx1, hx2 = min(x1, x2), max(x1, x2)
            hy = y1
            for (v_id, vx, vy1, vy2) in v_segs:
                if v_id == net.id:
                    continue
                if (hx1 + 7) < vx < (hx2 - 7) and (vy1 + 3) < hy < (vy2 - 3):
                    crossings[(net.id, idx)].append(vx)

    for key in crossings:
        crossings[key] = sorted(set(crossings[key]))
    return crossings


def dash_attr(style: str) -> str:
    if style == "dashed":
        return ' stroke-dasharray="8 5"'
    if style == "unit_dash":
        return ' stroke-dasharray="5 5"'
    if style == "dotted":
        return ' stroke-dasharray="3 5"'
    return ""


def opacity_attr(opacity: float, attr: str = "stroke-opacity") -> str:
    if opacity < 0.999:
        return f' {attr}="{opacity:.2f}"'
    return ""


def render_svg(
    canvas: Canvas,
    boxes: list[Box],
    nets: list[Net],
    tier_bands: list[tuple[str, str, int, int, int, int, str, str]],
) -> tuple[str, int]:
    """The SVG text and its number of line jumps."""
    CANVAS_W, CANVAS_H, SIDEBAR_W = canvas.width, canvas.height, canvas.sidebar_w
    LINK_STYLES = canvas.link_styles
    crossings = compute_crossings(nets)
    total_jumps = sum(len(xs) for xs in crossings.values())

    # Render muted unit_test nets FIRST so bright production wires sit on top!
    ordered_nets = [n for n in nets if n.kind == "unit_test"] + [n for n in nets if n.kind != "unit_test"]

    parts: list[str] = []
    parts.append(
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {CANVAS_W} {CANVAS_H}" '
        f'width="{CANVAS_W}" height="{CANVAS_H}" role="img" '
        f'aria-label="{html.escape(canvas.aria_label)}">'
    )
    parts.append(
        """  <defs>
    <style>
      .bg { fill: #0d1117; }
      .title { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 24px; font-weight: 700; fill: #f0f6fc; }
      .subtitle { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 13.5px; fill: #8b949e; }
      .tier-num { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 13px; font-weight: 800; letter-spacing: 0.8px; }
      .tier-sub { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 11.5px; font-weight: 600; fill: #cbd5e1; }
      .box-title { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 13.5px; font-weight: 700; }
      .box-sub { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 11.5px; fill: #cbd5e1; }
      .box-meta { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 9.5px; font-weight: 700; fill: #f8fafc; }
      .legend-txt { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; font-size: 12.2px; fill: #e6edf3; }
      .band-lbl { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 11px; font-weight: 700; letter-spacing: 0.7px; }
      .wire { fill: none; stroke-linecap: round; stroke-linejoin: round; }
      .halo { fill: none; stroke: #0d1117; stroke-linecap: round; stroke-linejoin: round; }
    </style>
    <pattern id="smallGrid" width="20" height="20" patternUnits="userSpaceOnUse">
      <path d="M 20 0 L 0 0 0 20" fill="none" stroke="#161b22" stroke-width="1"/>
    </pattern>
  </defs>"""
    )

    parts.append(f'  <rect width="{CANVAS_W}" height="{CANVAS_H}" class="bg" rx="12"/>')
    parts.append(f'  <rect width="{CANVAS_W}" height="{CANVAS_H}" fill="url(#smallGrid)" rx="12"/>')

    parts.append(f'  <text x="36" y="42" class="title">{canvas.title}</text>')
    parts.append(f'  <text x="36" y="66" class="subtitle">{canvas.subtitle}</text>')
    parts.append(f'  <line x1="36" y1="84" x2="{CANVAS_W - 36}" y2="84" stroke="#30363d" stroke-width="1.2"/>')

    # Tier bands + dedicated left sidebar cards
    parts.append("  <!-- ======================== TIER BANDS & SIDEBAR ======================== -->")
    for tier_code, tier_sub, x, y, w, h, color, style in tier_bands:
        d = ' stroke-dasharray="6 4"' if style != "solid" else ""
        parts.append(
            f'  <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="8" '
            f'fill="{color}" fill-opacity="0.04" stroke="{color}" stroke-opacity="0.28" stroke-width="1.4"{d}/>'
        )
        parts.append(
            f'  <rect x="{x}" y="{y}" width="{SIDEBAR_W - x + 10}" height="{h}" rx="8" '
            f'fill="{color}" fill-opacity="0.11" stroke="{color}" stroke-opacity="0.4" stroke-width="1.2"/>'
        )
        cx_sb = (x + SIDEBAR_W + 10) // 2
        parts.append(f'  <text x="{cx_sb}" y="{y + 34}" text-anchor="middle" class="tier-num" fill="{color}">{html.escape(tier_code)}</text>')
        for si, sline in enumerate(tier_sub.split("\n")):
            parts.append(
                f'  <text x="{cx_sb}" y="{y + 56 + si * 16}" text-anchor="middle" class="tier-sub">{html.escape(sline)}</text>'
            )

    # Bottom-up direction indicator
    parts.append(f'  <line x1="20" y1="{CANVAS_H - 100}" x2="20" y2="128" stroke="#475569" stroke-width="2" stroke-dasharray="4 4"/>')
    parts.append('  <polygon points="20,120 15,131 25,131" fill="#64748b"/>')

    # Wires pass 1: Vertical segments (unit_test painted first)
    parts.append("  <!-- ======================== WIRE ROUTING (VERTICAL) ======================== -->")
    for net in ordered_nets:
        da = dash_attr(net.style)
        oa = opacity_attr(net.opacity, "stroke-opacity")
        for (x1, y1, x2, y2) in net.segments:
            if x1 == x2:
                parts.append(
                    f'  <path d="M {x1} {y1} L {x2} {y2}" class="wire" stroke="{net.color}" stroke-width="{net.width}"{da}{oa}/>'
                )

    # Wires pass 2: Horizontal segments with semicircle line-jump arcs
    parts.append("  <!-- ======================== WIRE ROUTING (HORIZONTAL + LINE JUMPS) ======================== -->")
    r = 6
    for net in ordered_nets:
        da = dash_attr(net.style)
        oa = opacity_attr(net.opacity, "stroke-opacity")
        for idx, (x1, y1, x2, y2) in enumerate(net.segments):
            if y1 != y2:
                continue
            sx, ex = min(x1, x2), max(x1, x2)
            hy = y1
            jumps = crossings.get((net.id, idx), [])
            if not jumps:
                parts.append(
                    f'  <path d="M {sx} {hy} L {ex} {hy}" class="wire" stroke="{net.color}" stroke-width="{net.width}"{da}{oa}/>'
                )
            else:
                d_cmds = [f"M {sx} {hy}"]
                halo_paths = []
                for jx in jumps:
                    if jx - r <= sx or jx + r >= ex:
                        continue
                    d_cmds.append(f"L {jx - r} {hy}")
                    d_cmds.append(f"A {r} {r} 0 0 1 {jx + r} {hy}")
                    halo_paths.append(f"M {jx - r} {hy} A {r} {r} 0 0 1 {jx + r} {hy}")
                d_cmds.append(f"L {ex} {hy}")
                for hp in halo_paths:
                    parts.append(f'  <path d="{hp}" class="halo" stroke-width="{net.width + 3.8}"/>')
                parts.append(
                    f'  <path d="{" ".join(d_cmds)}" class="wire" stroke="{net.color}" stroke-width="{net.width}"{da}{oa}/>'
                )

    # Junction dots & arrowheads
    parts.append("  <!-- ======================== JUNCTIONS & ARROWHEADS ======================== -->")
    for net in ordered_nets:
        fo = opacity_attr(net.opacity, "fill-opacity")
        so = opacity_attr(net.opacity, "stroke-opacity")
        for (dx, dy) in net.dots:
            parts.append(f'  <circle cx="{dx}" cy="{dy}" r="4.0" fill="{net.color}"{fo} stroke="#0d1117"{so} stroke-width="1.4"/>')
        for (ax, ay) in net.up_arrows:
            parts.append(f'  <polygon points="{ax},{ay} {ax - 5},{ay + 9} {ax + 5},{ay + 9}" fill="{net.color}"{fo}/>')
        for (ax, ay) in net.left_arrows:
            parts.append(f'  <polygon points="{ax},{ay} {ax + 9},{ay - 5} {ax + 9},{ay + 5}" fill="{net.color}"{fo}/>')
        for (ax, ay) in net.right_arrows:
            parts.append(f'  <polygon points="{ax},{ay} {ax - 9},{ay - 5} {ax - 9},{ay + 5}" fill="{net.color}"{fo}/>')

    # Component Boxes
    parts.append("  <!-- ======================== COMPONENT BOXES ======================== -->")
    for b in boxes:
        fill, stroke, pill_bg, title_col = ZONE_COLORS[b.zone]
        da = ' stroke-dasharray="5 4"' if b.dashed else ""
        parts.append(
            f'  <rect x="{b.x}" y="{b.y}" width="{b.w}" height="{b.h}" rx="8" '
            f'fill="{fill}" stroke="{stroke}" stroke-width="2"{da}/>'
        )
        if b.meta:
            pw = pill_width(b.meta)
            px = b.x + b.w - pw - 8
            py = b.y + 7
            parts.append(f'  <rect x="{px}" y="{py}" width="{pw}" height="17" rx="4" fill="{pill_bg}" fill-opacity="0.9"/>')
            parts.append(
                f'  <text x="{px + pw // 2}" y="{py + 12}" text-anchor="middle" class="box-meta">{html.escape(b.meta)}</text>'
            )
            title_y = b.y + 44
            sub_y = b.y + 66
        else:
            title_y = b.y + 34
            sub_y = b.y + 58

        parts.append(
            f'  <text x="{b.cx}" y="{title_y}" text-anchor="middle" class="box-title" fill="{title_col}">{html.escape(b.title)}</text>'
        )
        if b.subtitle:
            parts.append(
                f'  <text x="{b.cx}" y="{sub_y}" text-anchor="middle" class="box-sub">{html.escape(b.subtitle)}</text>'
            )

    # Legend bar — 1-to-1 strictly matching LINK_STYLES & ZONE_COLORS!
    ly = CANVAS_H - 68
    parts.append(f'  <rect x="28" y="{ly}" width="{CANVAS_W - 56}" height="56" rx="8" fill="#161b22" stroke="#30363d" stroke-width="1.5"/>')
    parts.append(f'  <text x="52" y="{ly + 24}" class="band-lbl" fill="#94a3b8">LEGEND</text>')

    legend_links = canvas.legend_links
    for ix, kind in legend_links:
        col, st, sw, op, label = LINK_STYLES[kind]
        da = dash_attr(st)
        oa = opacity_attr(op, "stroke-opacity")
        parts.append(f'  <line x1="{ix}" y1="{ly + 19}" x2="{ix + 36}" y2="{ly + 19}" stroke="{col}" stroke-width="{max(2.2, sw):.1f}"{da}{oa}/>')
        parts.append(f'  <text x="{ix + 44}" y="{ly + 23}" class="legend-txt">{label}</text>')

    jx = canvas.jump_legend_x
    jy = ly + 19
    parts.append(f'  <path d="M {jx} {jy} L {jx + 12} {jy} A 6 6 0 0 1 {jx + 24} {jy} L {jx + 36} {jy}" class="wire" stroke="#cbd5e1" stroke-width="2.4"/>')
    parts.append(f'  <text x="{jx + 44}" y="{jy + 4}" class="legend-txt">Line jump (crossing)</text>')

    zones_legend = canvas.zone_legend
    for zx, zcol, zlbl in zones_legend:
        parts.append(f'  <rect x="{zx}" y="{ly + 35}" width="13" height="13" rx="3" fill="{zcol}" fill-opacity="0.3" stroke="{zcol}" stroke-width="1.6"/>')
        parts.append(f'  <text x="{zx + 21}" y="{ly + 46}" class="legend-txt">{zlbl}</text>')

    parts.append("</svg>")
    return "\n".join(parts) + "\n", total_jumps
