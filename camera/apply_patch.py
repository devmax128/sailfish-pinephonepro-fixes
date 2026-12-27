#!/usr/bin/env python3
"""Minimal strict unified diff applier (Sailfish OS does not ship patch).

usage: apply_patch.py PATCH DIRECTORY    (paths in PATCH use the a/ b/ prefix)
"""
import os
import re
import sys


def main(patch, root):
    files = {}
    path = hunk = None
    for line in open(patch, encoding="utf-8"):
        if line.startswith("--- "):
            continue
        if line.startswith("+++ "):
            path = line.split()[1][2:]
            files[path] = []
        elif line.startswith("@@"):
            start = int(re.match(r"@@ -(\d+)", line).group(1))
            hunk = (start, [], [])
            files[path].append(hunk)
        else:
            if line[0] in " -":
                hunk[1].append(line[1:])
            if line[0] in " +":
                hunk[2].append(line[1:])
    result = {}
    for path, hunks in files.items():
        lines = open(os.path.join(root, path), encoding="utf-8").readlines()
        for start, old, new in reversed(hunks):
            at = start - 1
            if lines[at:at + len(old)] != old:
                sys.exit("%s: line %d differs, this patch is for another version" % (path, start))
            lines[at:at + len(old)] = new
        result[path] = lines
    for path, lines in result.items():
        with open(os.path.join(root, path), "w", encoding="utf-8") as f:
            f.writelines(lines)


main(*sys.argv[1:])
