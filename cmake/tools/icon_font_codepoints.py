#!/usr/bin/env python3
"""
Resolve icon names (e.g., "partly_cloudy_day") to the codepoints of an icon font, and
generate a C++ header with UTF-8 string constants for them (e.g., kPartlyCloudyDay).

Names are taken from the ligatures of the font (as in Material Symbols, where typing the
name gives the icon), or else from the glyph names.

Usage: icon_font_codepoints.py <font> <output header> <namespace> <icon name> [...]

Prints the codepoints as an lv_font_conv range, e.g., "0xe81a,0xf172".
"""

import difflib
import os
import re
import sys

try:
    from fontTools.ttLib import TTFont
except ImportError:
    print("fontTools is needed for icon fonts: pip install fonttools", file=sys.stderr)
    sys.exit(1)

# Icon fonts place their icons in the Private Use Area
PRIVATE_USE_AREA = 0xE000


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(1)


def glyph_codepoints(font):
    "Glyph name -> its codepoints, lowest first"
    out = {}
    for codepoint, glyph in sorted(font.getBestCmap().items()):
        out.setdefault(glyph, []).append(codepoint)
    return out


def ligatures(font):
    "Yield the (component glyphs, ligature glyph) of all ligature substitutions"
    if "GSUB" not in font:
        return

    for lookup in font["GSUB"].table.LookupList.Lookup:
        for subtable in lookup.SubTable:
            # Extension subtables wrap the real one
            subtable = getattr(subtable, "ExtSubTable", subtable)
            for first, entries in getattr(subtable, "ligatures", {}).items():
                for ligature in entries:
                    yield [first] + ligature.Component, ligature.LigGlyph


def icon_names(font, codepoints):
    "Icon name -> glyph name, from the ligatures and the glyph names"
    # The characters of the ligatures. Upper and lower case share glyphs, so lower case
    char_of = {
        glyph: chr(cps[0]).lower() for glyph, cps in codepoints.items() if cps[0] < 0x80
    }

    names = {}
    for glyphs, ligature_glyph in ligatures(font):
        if all(glyph in char_of for glyph in glyphs):
            names.setdefault("".join(char_of[glyph] for glyph in glyphs), ligature_glyph)

    for glyph in codepoints:
        names.setdefault(glyph, glyph)

    return names


def icon_codepoint(cps):
    "One of the codepoints of a glyph (aliases share glyphs), preferring icons"
    icons = [codepoint for codepoint in cps if codepoint >= PRIVATE_USE_AREA]
    return icons[0] if icons else cps[0]


def constant_name(name):
    "partly_cloudy_day -> kPartlyCloudyDay"
    parts = [part for part in re.split(r"[^0-9A-Za-z]+", name) if part]
    return "k" + "".join(part[0].upper() + part[1:] for part in parts)


def utf8_literal(codepoint):
    return '"' + "".join(f"\\x{byte:02x}" for byte in chr(codepoint).encode("utf-8")) + '"'


def generate_header(font_path, namespace, icons):
    lines = [
        f"// Generated from {os.path.basename(font_path)} by icon_font_codepoints.py",
        "#pragma once",
        "",
        f"namespace {namespace}",
        "{",
        "",
    ]
    for name, codepoint in icons:
        lines.append(
            f"constexpr auto {constant_name(name)} = {utf8_literal(codepoint)}; "
            f"// {name}, U+{codepoint:04X}"
        )
    lines += ["", f"}} // namespace {namespace}", ""]

    return "\n".join(lines)


def write_if_changed(path, content):
    "Avoids rebuilding the users of the header on each configure"
    try:
        with open(path, "r", encoding="utf-8") as f:
            if f.read() == content:
                return
    except FileNotFoundError:
        pass

    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(content)


def main(argv):
    if len(argv) < 5:
        fail(__doc__)

    font_path, header_path, namespace, wanted = argv[1], argv[2], argv[3], argv[4:]

    font = TTFont(font_path)
    codepoints = glyph_codepoints(font)
    names = icon_names(font, codepoints)

    icons = []
    constants = {}
    for name in wanted:
        if name not in names:
            close = difflib.get_close_matches(name, names.keys(), n=5)
            fail(f"No icon '{name}' in {font_path}. Close matches: {', '.join(close)}")

        constant = constant_name(name)
        if constant in constants:
            if constants[constant] != name:
                fail(f"'{name}' and '{constants[constant]}' both become {constant}")
            continue
        constants[constant] = name

        icons.append((name, icon_codepoint(codepoints[names[name]])))

    write_if_changed(header_path, generate_header(font_path, namespace, icons))

    # Each codepoint once, for lv_font_conv
    print(",".join(hex(codepoint) for codepoint in sorted({cp for _, cp in icons})), end="")


if __name__ == "__main__":
    main(sys.argv)
