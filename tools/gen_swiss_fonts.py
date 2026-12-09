#!/usr/bin/env python3
"""
Deterministic 1-bit monochrome font and icon generator for the "Swiss RLCD"
400x300 design system (specs/007-swiss-rlcd-home-screen).

Uses Windows GDI font rasterization with crisp binary thresholding (zero AA
pixels in output) to generate Flash-only C bitmap tables in:
    components/display_rlcd/display_fonts_swiss.c
"""

from __future__ import annotations

import ctypes
from ctypes import wintypes
import math
from pathlib import Path
from typing import Dict, List, Tuple


# ---------------------------------------------------------------------------
# Win32 GDI bindings (standard library only, no external dependencies)
# ---------------------------------------------------------------------------
gdi32 = ctypes.windll.gdi32

BI_RGB = 0
ANTIALIASED_QUALITY = 4
DEFAULT_CHARSET = 1
WHITENESS = 0x00FF0062


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [
        ("biSize", wintypes.DWORD),
        ("biWidth", wintypes.LONG),
        ("biHeight", wintypes.LONG),
        ("biPlanes", wintypes.WORD),
        ("biBitCount", wintypes.WORD),
        ("biCompression", wintypes.DWORD),
        ("biSizeImage", wintypes.DWORD),
        ("biXPelsPerMeter", wintypes.LONG),
        ("biYPelsPerMeter", wintypes.LONG),
        ("biClrUsed", wintypes.DWORD),
        ("biClrImportant", wintypes.DWORD),
    ]


class BITMAPINFO(ctypes.Structure):
    _fields_ = [
        ("bmiHeader", BITMAPINFOHEADER),
        ("bmiColors", wintypes.DWORD * 3),
    ]


class LOGFONTW(ctypes.Structure):
    _fields_ = [
        ("lfHeight", wintypes.LONG),
        ("lfWidth", wintypes.LONG),
        ("lfEscapement", wintypes.LONG),
        ("lfOrientation", wintypes.LONG),
        ("lfWeight", wintypes.LONG),
        ("lfItalic", wintypes.BYTE),
        ("lfUnderline", wintypes.BYTE),
        ("lfStrikeOut", wintypes.BYTE),
        ("lfCharSet", wintypes.BYTE),
        ("lfOutPrecision", wintypes.BYTE),
        ("lfClipPrecision", wintypes.BYTE),
        ("lfQuality", wintypes.BYTE),
        ("lfPitchAndFamily", wintypes.BYTE),
        ("lfFaceName", wintypes.WCHAR * 32),
    ]


class TEXTMETRICW(ctypes.Structure):
    _fields_ = [
        ("tmHeight", wintypes.LONG),
        ("tmAscent", wintypes.LONG),
        ("tmDescent", wintypes.LONG),
        ("tmInternalLeading", wintypes.LONG),
        ("tmExternalLeading", wintypes.LONG),
        ("tmAveCharWidth", wintypes.LONG),
        ("tmMaxCharWidth", wintypes.LONG),
        ("tmWeight", wintypes.LONG),
        ("tmOverhang", wintypes.LONG),
        ("tmDigitizedAspectX", wintypes.LONG),
        ("tmDigitizedAspectY", wintypes.LONG),
        ("tmFirstChar", wintypes.WCHAR),
        ("tmLastChar", wintypes.WCHAR),
        ("tmDefaultChar", wintypes.WCHAR),
        ("tmBreakChar", wintypes.WCHAR),
        ("tmItalic", wintypes.BYTE),
        ("tmUnderlined", wintypes.BYTE),
        ("tmStruckOut", wintypes.BYTE),
        ("tmPitchAndFamily", wintypes.BYTE),
        ("tmCharSet", wintypes.BYTE),
    ]


CANVAS_W = 256
CANVAS_H = 256
ORIGIN_X = 40
ORIGIN_Y = 32


def pack_rows_msb(grid: List[List[int]]) -> List[int]:
    """Pack a 2D 0/1 grid (row-major) into MSB-left bytes padded per row."""
    if not grid or not grid[0]:
        return []
    out: List[int] = []
    w = len(grid[0])
    bytes_per_row = (w + 7) // 8
    for row in grid:
        for b_idx in range(bytes_per_row):
            byte_val = 0
            for bit in range(8):
                x = b_idx * 8 + bit
                if x < w and row[x]:
                    byte_val |= 0x80 >> bit
            out.append(byte_val)
    return out


class GdiRasterizer:
    def __init__(self) -> None:
        self.hdc = gdi32.CreateCompatibleDC(0)
        bmi = BITMAPINFO()
        bmi.bmiHeader.biSize = ctypes.sizeof(BITMAPINFOHEADER)
        bmi.bmiHeader.biWidth = CANVAS_W
        bmi.bmiHeader.biHeight = -CANVAS_H  # top-down DIB
        bmi.bmiHeader.biPlanes = 1
        bmi.bmiHeader.biBitCount = 32
        bmi.bmiHeader.biCompression = BI_RGB
        bits = ctypes.c_void_p()
        self.hbmp = gdi32.CreateDIBSection(
            self.hdc, ctypes.byref(bmi), 0, ctypes.byref(bits), 0, 0
        )
        self.old_bmp = gdi32.SelectObject(self.hdc, self.hbmp)
        self.buf = (ctypes.c_uint32 * (CANVAS_W * CANVAS_H)).from_address(bits.value)

    def close(self) -> None:
        gdi32.SelectObject(self.hdc, self.old_bmp)
        gdi32.DeleteObject(self.hbmp)
        gdi32.DeleteDC(self.hdc)

    def rasterize_font(
        self,
        name: str,
        face: str,
        weight: int,
        lf_height: int,
        chars: str,
        threshold: int = 136,
        monospace_adv: int | None = None,
        space_adv: int = 6,
    ) -> Tuple[int, int, List[dict]]:
        lf = LOGFONTW()
        lf.lfHeight = lf_height
        lf.lfWeight = weight
        lf.lfCharSet = DEFAULT_CHARSET
        lf.lfQuality = ANTIALIASED_QUALITY
        lf.lfFaceName = face
        hfont = gdi32.CreateFontIndirectW(ctypes.byref(lf))
        old_font = gdi32.SelectObject(self.hdc, hfont)

        tm = TEXTMETRICW()
        gdi32.GetTextMetricsW(self.hdc, ctypes.byref(tm))

        gdi32.SetBkColor(self.hdc, 0x00FFFFFF)
        gdi32.SetTextColor(self.hdc, 0x00000000)

        # Measure reference '0' (or 'H') to align y_offset cleanly to cap-top = 0
        ref_y0 = self._measure_top_y("0")

        glyphs: List[dict] = []
        max_h = 0
        for ch in chars:
            cp = ord(ch)
            if ch == " ":
                glyphs.append(
                    {
                        "cp": cp,
                        "char": ch,
                        "w": 0,
                        "h": 0,
                        "adv": monospace_adv if monospace_adv else space_adv,
                        "x_off": 0,
                        "y_off": 0,
                        "bytes": [],
                    }
                )
                continue

            sz = wintypes.SIZE()
            gdi32.GetTextExtentPoint32W(self.hdc, ch, 1, ctypes.byref(sz))
            gdi_adv = int(sz.cx)

            gdi32.PatBlt(self.hdc, 0, 0, CANVAS_W, CANVAS_H, WHITENESS)
            gdi32.TextOutW(self.hdc, ORIGIN_X, ORIGIN_Y, ch, 1)

            min_x, max_x = CANVAS_W, -1
            min_y, max_y = CANVAS_H, -1
            for y in range(CANVAS_H):
                row_base = y * CANVAS_W
                for x in range(CANVAS_W):
                    pix = self.buf[row_base + x] & 0xFF
                    if pix < threshold:
                        if x < min_x:
                            min_x = x
                        if x > max_x:
                            max_x = x
                        if y < min_y:
                            min_y = y
                        if y > max_y:
                            max_y = y

            if max_x < min_x or max_y < min_y:
                glyphs.append(
                    {
                        "cp": cp,
                        "char": ch,
                        "w": 0,
                        "h": 0,
                        "adv": monospace_adv if monospace_adv else max(1, gdi_adv),
                        "x_off": 0,
                        "y_off": 0,
                        "bytes": [],
                    }
                )
                continue

            gw = max_x - min_x + 1
            gh = max_y - min_y + 1
            grid: List[List[int]] = []
            for y in range(min_y, max_y + 1):
                row_base = y * CANVAS_W
                grid.append(
                    [1 if (self.buf[row_base + x] & 0xFF) < threshold else 0 for x in range(min_x, max_x + 1)]
                )

            y_off = min_y - ref_y0
            if monospace_adv is not None:
                adv = monospace_adv
                x_off = (monospace_adv - gw) // 2
                if ch == "-" and max_h > gh:
                    y_off = (max_h - gh) // 2
            else:
                adv = max(gw + 1, gdi_adv)
                x_off = max(0, min_x - ORIGIN_X)
                # Clamp x_off so tight kerning never pushes outside advance
                if x_off + gw > adv:
                    adv = x_off + gw + 1

            max_h = max(max_h, max(0, y_off) + gh)
            glyphs.append(
                {
                    "cp": cp,
                    "char": ch,
                    "w": gw,
                    "h": gh,
                    "adv": adv,
                    "x_off": x_off,
                    "y_off": y_off,
                    "bytes": pack_rows_msb(grid),
                }
            )

        gdi32.SelectObject(self.hdc, old_font)
        gdi32.DeleteObject(hfont)
        return max_h, ref_y0, glyphs

    def _measure_top_y(self, ch: str) -> int:
        gdi32.PatBlt(self.hdc, 0, 0, CANVAS_W, CANVAS_H, WHITENESS)
        gdi32.TextOutW(self.hdc, ORIGIN_X, ORIGIN_Y, ch, 1)
        for y in range(CANVAS_H):
            row_base = y * CANVAS_W
            for x in range(CANVAS_W):
                if (self.buf[row_base + x] & 0xFF) < 136:
                    return y
        return ORIGIN_Y


# ---------------------------------------------------------------------------
# Pixel-perfect 1-bit Swiss RLCD Icons
# ---------------------------------------------------------------------------
def make_grid(w: int, h: int) -> List[List[int]]:
    return [[0 for _ in range(w)] for _ in range(h)]


def set_px(g: List[List[int]], x: int, y: int, val: int = 1) -> None:
    if 0 <= y < len(g) and 0 <= x < len(g[0]):
        g[y][x] = val


def draw_thick_line(g: List[List[int]], x0: float, y0: float, x1: float, y1: float, r: float) -> None:
    h = len(g)
    w = len(g[0])
    dx = x1 - x0
    dy = y1 - y0
    len2 = dx * dx + dy * dy
    for y in range(h):
        for x in range(w):
            if len2 <= 1e-6:
                d = math.hypot(x - x0, y - y0)
            else:
                t = max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / len2))
                px = x0 + t * dx
                py = y0 + t * dy
                d = math.hypot(x - px, y - py)
            if d <= r:
                g[y][x] = 1


def draw_ring_arc(
    g: List[List[int]],
    cx: float,
    cy: float,
    r_inner: float,
    r_outer: float,
    deg_min: float,
    deg_max: float,
) -> None:
    """Draw a crisp 1-bit circular arc centered at (cx, cy) pointing up (-90 deg)."""
    h = len(g)
    w = len(g[0])
    for y in range(h):
        for x in range(w):
            dx = x - cx
            dy = y - cy
            dist = math.hypot(dx, dy)
            if r_inner <= dist <= r_outer:
                ang = math.degrees(math.atan2(dy, dx))
                if deg_min <= ang <= deg_max:
                    g[y][x] = 1


def build_wifi_icon(connected: bool) -> Tuple[int, int, List[int]]:
    w, h = 18, 14
    g = make_grid(w, h)
    cx, cy = 8.5, 11.8
    # Outer 2px arc (r=10.3..12.1), middle 2px arc (r=6.3..8.1), bottom 2x2 dot
    draw_ring_arc(g, cx, cy, 10.3, 12.1, -134.0, -46.0)
    draw_ring_arc(g, cx, cy, 6.3, 8.1, -132.0, -48.0)
    # 2x2 dot at bottom center
    set_px(g, 8, 11, 1)
    set_px(g, 9, 11, 1)
    set_px(g, 8, 12, 1)
    set_px(g, 9, 12, 1)

    if not connected:
        # Clear 1px halo along diagonal slash, then draw crisp 2px diagonal line
        for y in range(h):
            for x in range(w):
                dx = 15.0
                dy = 11.0
                t = max(0.0, min(1.0, ((x - 1.0) * dx + (y - 1.0) * dy) / (dx * dx + dy * dy)))
                d = math.hypot(x - (1.0 + t * dx), y - (1.0 + t * dy))
                if d <= 1.8:
                    g[y][x] = 0
        draw_thick_line(g, 1.5, 1.5, 15.5, 12.0, 0.85)
    return w, h, pack_rows_msb(g)


def build_thermometer_icon() -> Tuple[int, int, List[int]]:
    """22x42 px outline thermometer with strict 2px stroke + thin inner mercury accent."""
    w, h = 22, 42
    g = make_grid(w, h)
    cx = 10.5
    bulb_cy = 31.5
    bulb_r_out = 9.0
    bulb_r_in = 7.0
    stem_half_out = 4.5
    stem_half_in = 2.5

    for y in range(h):
        for x in range(w):
            db = math.hypot(x - cx, y - bulb_cy)
            dx = abs(x - cx)
            # Keep stem opening clear into the bulb interior
            in_bulb_ring = (bulb_r_in <= db <= bulb_r_out) and (y >= 24) and not (y < bulb_cy and dx < stem_half_in)
            in_stem_top_cap = math.hypot(x - cx, y - 5.0)
            in_top_arc = (2.5 <= in_stem_top_cap <= 4.5) and y <= 5
            in_stem_walls = (5 <= y <= 26) and (stem_half_in <= dx <= stem_half_out) and (db >= bulb_r_in)
            if in_bulb_ring or in_top_arc or in_stem_walls:
                g[y][x] = 1

    # Minimal 1 thin inner accent: 2px mercury column + small bulb core
    for y in range(13, 30):
        set_px(g, 10, y, 1)
        set_px(g, 11, y, 1)
    for y in range(29, 35):
        for x in range(8, 14):
            if math.hypot(x - cx, y - bulb_cy) <= 2.6:
                g[y][x] = 1

    return w, h, pack_rows_msb(g)


def build_droplet_icon() -> Tuple[int, int, List[int]]:
    """28x36 px outline droplet with strict 2px stroke + thin inner highlight."""
    w, h = 28, 36
    g = make_grid(w, h)
    cx = 13.5

    # Parametric teardrop SDF via outline curve:
    # Lower semicircle centered at (cx, 23.0) radius R=11.0; upper tapered cone meeting at (cx, 1.5)
    def droplet_sdf(px: float, py: float) -> float:
        cy = 22.8
        r = 11.2
        if py >= cy:
            return math.hypot(px - cx, py - cy) - r
        # Tangent join at y = cy - r*sin(theta) -> smooth cubic/cone blend
        # Linear half-width from 0 at y=1.5 to r at y=cy with slight convex curvature
        t = max(0.0, min(1.0, (py - 1.5) / (cy - 1.5)))
        half_w = r * (t ** 0.85)
        dx = abs(px - cx) - half_w
        if py < 1.5:
            return math.hypot(abs(px - cx), 1.5 - py)
        # Approximate perpendicular distance to curve
        slope = r * 0.85 / (cy - 1.5)
        return dx / math.hypot(1.0, slope)

    for y in range(h):
        for x in range(w):
            d = droplet_sdf(float(x), float(y))
            if -2.0 <= d <= 0.0:
                g[y][x] = 1

    # Minimal inner glint curve (2px thin arc on lower-left)
    draw_ring_arc(g, cx, 22.8, 5.8, 7.4, 118.0, 165.0)
    return w, h, pack_rows_msb(g)


def format_c_array(name: str, data: List[int]) -> str:
    lines = [f"static const uint8_t {name}[{max(1, len(data))}] = {{"]
    if not data:
        lines.append("    0x00U")
    else:
        for i in range(0, len(data), 12):
            chunk = ", ".join(f"0x{b:02X}U" for b in data[i : i + 12])
            comma = "," if (i + 12) < len(data) else ""
            lines.append(f"    {chunk}{comma}")
    lines.append("};")
    return "\n".join(lines)


def main() -> None:
    repo_root = Path(__file__).resolve().parent.parent
    out_path = repo_root / "components" / "display_rlcd" / "display_fonts_swiss.c"

    uk_upper = "АБВГҐДЕЄЖЗИІЇЙКЛМНОПРСТУФХЦЧШЩЬЮЯ"
    ascii_upper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    digits = "0123456789"

    font_specs = [
        {
            "id": "swiss_clock",
            "face": "Bahnschrift SemiBold",
            "weight": 600,
            "lf_height": -150,
            "chars": digits + "- ",
            "mono_adv": 70,
            "space_adv": 35,
        },
        {
            "id": "swiss_sensor",
            "face": "Bahnschrift SemiCondensed",
            "weight": 600,
            "lf_height": -64,
            "chars": digits + ".-+°% ",
            "mono_adv": None,
            "space_adv": 14,
        },
        {
            "id": "swiss_date",
            "face": "Bahnschrift SemiCondensed",
            "weight": 600,
            "lf_height": -23,
            "chars": " " + digits + "-,.:'…()" + ascii_upper + uk_upper,
            "mono_adv": None,
            "space_adv": 6,
        },
        {
            "id": "swiss_status",
            "face": "Bahnschrift SemiCondensed",
            "weight": 600,
            "lf_height": -20,
            "chars": " " + digits + "-,.:/'()°%…" + ascii_upper + uk_upper,
            "mono_adv": None,
            "space_adv": 5,
        },
    ]

    rast = GdiRasterizer()
    try:
        rendered_fonts: Dict[str, Tuple[int, List[dict]]] = {}
        for spec in font_specs:
            line_h, _ref_y, glyphs = rast.rasterize_font(
                name=spec["id"],
                face=spec["face"],
                weight=spec["weight"],
                lf_height=spec["lf_height"],
                chars=spec["chars"],
                monospace_adv=spec["mono_adv"],
                space_adv=spec["space_adv"],
            )
            glyphs.sort(key=lambda g: g["cp"])
            rendered_fonts[spec["id"]] = (line_h, glyphs)
            sample = next((g for g in glyphs if g["cp"] == ord("0")), glyphs[0])
            print(
                f"{spec['id']}: {len(glyphs)} glyphs, line_h={line_h}, "
                f"'0'={sample['w']}x{sample['h']} adv={sample['adv']}"
            )
    finally:
        rast.close()

    icons = {
        "wifi_ok": build_wifi_icon(True),
        "wifi_off": build_wifi_icon(False),
        "thermometer": build_thermometer_icon(),
        "droplet": build_droplet_icon(),
    }

    parts: List[str] = [
        "/* Auto-generated by tools/gen_swiss_fonts.py — DO NOT EDIT MANUALLY. */",
        '#include "display_fonts_priv.h"',
        "",
        "#include <stddef.h>",
        "",
    ]

    for spec in font_specs:
        fid = spec["id"]
        line_h, glyphs = rendered_fonts[fid]
        parts.append(f"/* -------------------------------------------------------------------------")
        parts.append(f" * Font: {fid} (line_h={line_h}, glyphs={len(glyphs)})")
        parts.append(f" * ------------------------------------------------------------------------- */")
        for g in glyphs:
            if g["bytes"]:
                parts.append(format_c_array(f"s_{fid}_g_{g['cp']:04X}", g["bytes"]))
        parts.append("")
        parts.append(f"static const display_bitmap_glyph_t s_{fid}_glyphs[{len(glyphs)}] = {{")
        for g in glyphs:
            ptr = f"s_{fid}_g_{g['cp']:04X}" if g["bytes"] else "NULL"
            parts.append(
                f"    {{ 0x{g['cp']:04X}U, {g['w']}U, {g['h']}U, {g['adv']}U, {g['x_off']}, {g['y_off']}, {ptr} }},"
            )
        parts.append("};")
        parts.append("")
        parts.append(f"static const display_bitmap_font_t s_{fid}_font = {{")
        parts.append(f"    .line_height = {line_h}U,")
        parts.append(f"    .glyph_count = {len(glyphs)}U,")
        parts.append(f"    .glyphs = s_{fid}_glyphs,")
        parts.append("};")
        parts.append("")

    parts.append("/* -------------------------------------------------------------------------")
    parts.append(" * Swiss RLCD 1-bit Icons (Flash-only)")
    parts.append(" * ------------------------------------------------------------------------- */")
    for icon_name, (iw, ih, ibytes) in icons.items():
        parts.append(format_c_array(f"s_icon_{icon_name}_bits", ibytes))
        parts.append(f"static const display_icon_1bpp_t s_icon_{icon_name} = {{")
        parts.append(f"    .width = {iw}U,")
        parts.append(f"    .height = {ih}U,")
        parts.append(f"    .bitmap = s_icon_{icon_name}_bits,")
        parts.append("};")
        parts.append("")

    parts.extend(
        [
            "const display_bitmap_font_t *display_fonts_get_swiss_font(display_font_id_t font_id)",
            "{",
            "    switch (font_id) {",
            "    case DISPLAY_FONT_SWISS_CLOCK:  return &s_swiss_clock_font;",
            "    case DISPLAY_FONT_SWISS_SENSOR: return &s_swiss_sensor_font;",
            "    case DISPLAY_FONT_SWISS_DATE:   return &s_swiss_date_font;",
            "    case DISPLAY_FONT_SWISS_STATUS: return &s_swiss_status_font;",
            "    default:                      return NULL;",
            "    }",
            "}",
            "",
            "const display_bitmap_glyph_t *display_fonts_find_glyph(const display_bitmap_font_t *font, uint32_t cp)",
            "{",
            "    if (font == NULL || font->glyphs == NULL || font->glyph_count == 0U) {",
            "        return NULL;",
            "    }",
            "    size_t lo = 0U;",
            "    size_t hi = font->glyph_count;",
            "    while (lo < hi) {",
            "        size_t mid = lo + (hi - lo) / 2U;",
            "        uint32_t mcp = font->glyphs[mid].cp;",
            "        if (mcp == cp) {",
            "            return &font->glyphs[mid];",
            "        }",
            "        if (mcp < cp) {",
            "            lo = mid + 1U;",
            "        } else {",
            "            hi = mid;",
            "        }",
            "    }",
            "    return NULL;",
            "}",
            "",
            "const display_icon_1bpp_t *display_fonts_get_swiss_icon(display_swiss_icon_id_t icon_id)",
            "{",
            "    switch (icon_id) {",
            "    case DISPLAY_SWISS_ICON_WIFI_OK:     return &s_icon_wifi_ok;",
            "    case DISPLAY_SWISS_ICON_WIFI_OFF:    return &s_icon_wifi_off;",
            "    case DISPLAY_SWISS_ICON_THERMOMETER: return &s_icon_thermometer;",
            "    case DISPLAY_SWISS_ICON_DROPLET:     return &s_icon_droplet;",
            "    default:                             return NULL;",
            "    }",
            "}",
            "",
        ]
    )

    out_path.write_text("\n".join(parts), encoding="utf-8")
    print(f"Wrote {out_path} ({out_path.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
