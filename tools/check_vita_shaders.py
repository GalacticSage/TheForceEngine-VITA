#!/usr/bin/env python3
"""Offline sanity check for shaders compiled by vitaGL on the PS Vita.

vitaGL translates GLSL to Cg at runtime, so mistakes only show up on the device.
This catches the ones that have bitten us so far:
  * identifiers that are reserved words in the Vita Cg compiler (e.g. "row"),
  * single-letter names the vitaGL translator #defines as swizzles (s, t, st, ...).

Usage: check_vita_shaders.py <shader files...>   (exit code 1 if issues are found)
"""
import re
import sys

RESERVED = set("""
    asm auto catch char class column column_major compile const_cast decl delete double dword
    dynamic_cast emit enum explicit extern fixed friend get goto half inline interface long matrix
    mutable namespace new operator packed pass pixelfragment pixelshader private protected public
    register reinterpret_cast row row_major sampler sampler_state shared short signed sizeof
    static_cast string switch technique template texture this throw try typedef typeid typename
    union unsigned using vector vertexfragment vertexshader virtual volatile
""".split())
# Defined as macros by vitaGL's GLSL translator header.
TRANSLATOR_MACROS = {"s", "t", "st", "ts", "ss", "tt", "vgl"}

IDENT = re.compile(r"(?<![.\w])[A-Za-z_]\w*")


def check(path):
    issues = 0
    with open(path, errors="replace") as f:
        for lineno, line in enumerate(f, 1):
            code = line.split("//")[0]
            for word in IDENT.findall(code):
                if word in RESERVED or word in TRANSLATOR_MACROS:
                    kind = "Cg reserved word" if word in RESERVED else "vitaGL translator macro"
                    print(f"{path}:{lineno}: '{word}' is a {kind}: {line.strip()}")
                    issues += 1
    return issues


def main():
    total = sum(check(p) for p in sys.argv[1:])
    if total:
        print(f"check_vita_shaders: {total} issue(s) found - rename these identifiers.")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
