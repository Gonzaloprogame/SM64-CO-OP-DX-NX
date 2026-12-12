#!/usr/bin/env python3
"""Turns the addresses of a crash report into functions and source lines.

    python3 scripts/symbolize.py <log.txt | atmosphere crash report> [sm64coopdx.elf]

Reads every "sm64coopdx + 0x<offset>" in the file (the game's own crash report in
log.txt, or an Atmosphère report from /atmosphere/crash_reports/) and prints each line
followed by the function, file and line from the .elf. The .elf must be the one built
together with the .nro that crashed (build/src/build/us_pc/sm64coopdx.elf after a build;
releases are kept in build/symbols/). Return addresses (backtrace, stack scan, LR) are
looked up at the call instruction (offset - 4).

Uses aarch64-none-elf-addr2line from $DEVKITPRO, or the sm64coopdx-nx-build Docker image.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATTERN = re.compile(r"sm64coopdx \+ 0x([0-9a-fA-F]+)")
RETURN_HINTS = ("ra ", "ReturnAddress", "LR", "] ")


def addr2line(elf, offsets):
    args = ["-f", "-C", "-i", "-p", "-e"]
    devkitpro = os.environ.get("DEVKITPRO", "")
    tool = os.path.join(devkitpro, "devkitA64/bin/aarch64-none-elf-addr2line")
    hexes = ["0x%x" % o for o in offsets]
    if devkitpro and os.path.exists(tool):
        cmd = [tool] + args + [elf] + hexes
    else:
        elf_abs = os.path.abspath(elf)
        image = os.environ.get("DEVKITPRO_IMAGE", "sm64coopdx-nx-build")
        cmd = ["docker", "run", "--rm", "-v", "%s:/sym.elf:ro" % elf_abs, image,
               "/opt/devkitpro/devkitA64/bin/aarch64-none-elf-addr2line"] + args + ["/sym.elf"] + hexes
    out = subprocess.run(cmd, check=True, capture_output=True, text=True).stdout
    # One entry per address; inlined frames continue on lines starting with " (inlined by)".
    entries, current = [], None
    for line in out.splitlines():
        if line.startswith(" (inlined by)") and current is not None:
            current.append(line.strip())
        else:
            current = [line.strip()]
            entries.append(current)
    if len(entries) != len(offsets):
        raise SystemExit("addr2line returned %d entries for %d addresses" % (len(entries), len(offsets)))
    return entries


def main():
    if len(sys.argv) < 2:
        print(__doc__.strip())
        return 2
    report = sys.argv[1]
    elf = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, "build/src/build/us_pc/sm64coopdx.elf")
    with open(report, "r", errors="replace") as f:
        lines = f.read().splitlines()

    lookups = []  # (line index, offset used for the lookup)
    for i, line in enumerate(lines):
        for m in PATTERN.finditer(line):
            off = int(m.group(1), 16)
            is_return = any(h in line for h in RETURN_HINTS) and not line.lstrip().startswith(("PC", "FAR", "X"))
            lookups.append((i, off - 4 if is_return and off >= 4 else off))
    if not lookups:
        print("no 'sm64coopdx + 0x...' addresses in %s" % report)
        return 1

    results = addr2line(elf, [o for _, o in lookups])
    by_line = {}
    for (i, off), entry in zip(lookups, results):
        by_line.setdefault(i, []).append((off, entry))
    for i, line in enumerate(lines):
        print(line)
        for off, entry in by_line.get(i, []):
            print("      -> [0x%x] %s" % (off, entry[0]))
            for inl in entry[1:]:
                print("         %s" % inl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
