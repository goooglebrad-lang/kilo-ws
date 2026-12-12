#!/usr/bin/env python3
"""Conservative static-asset minifier (no external dependencies).

Minifies HTML, CSS and JavaScript in place and optionally writes a gzip variant
for each output. It is intentionally conservative: JavaScript is not renamed or
bundled, string/template literals are preserved byte-for-byte, and only comments
and whitespace are removed. This keeps the ordered classic <script> files valid
under file:// and avoids the hazards of a full JS parser (regex literals, URL
strings, division).

Usage:
    minify.py --in <dir> --out <dir> [--gzip]

Only index.html, style.css and *.js directly in js/, js/components/ and
js/sections/ are processed. Other files, directories and symlinks are skipped
before reading; new production asset locations must be explicitly allowed.
"""

import argparse
import gzip
import os
import re
import sys
import tempfile

PRODUCTION_FILES = {"index.html", "style.css"}
PRODUCTION_JS_DIRS = {"js", "js/components", "js/sections"}

def minify_html(s):
    s = re.sub(r"<!--.*?-->", "", s, flags=re.S)
    s = re.sub(r"\s+", " ", s)
    return s.strip()

def minify_css(s):
    s = re.sub(r"/\*.*?\*/", "", s, flags=re.S)
    s = re.sub(r"\s+", " ", s)
    s = re.sub(r"\s*([{}:;,>])\s*", r"\1", s)
    return s.strip()

def minify_js(s):
    out = []
    i = 0
    n = len(s)
    pending_space = False

    while i < n:
        c = s[i]

        # String / template literal: copy verbatim (including escapes).
        if c in ('"', "'", "`"):
            if pending_space and out and out[-1] not in " \n":
                out.append(" ")
            pending_space = False
            quote = c
            out.append(quote)
            i += 1
            while i < n:
                ch = s[i]
                out.append(ch)
                i += 1
                if ch == "\\" and i < n:
                    out.append(s[i])
                    i += 1
                    continue
                if ch == quote:
                    break
            continue

        # Line comment: drop to end of line, keep the newline.
        if c == "/" and i + 1 < n and s[i + 1] == "/":
            pending_space = False
            i += 2
            while i < n and s[i] not in "\r\n":
                i += 1
            if i < n and s[i] == "\r":
                i += 1
            if i < n and s[i] == "\n":
                i += 1
            _append_newline(out)
            continue

        # Block comment: drop, but keep token separation.
        if c == "/" and i + 1 < n and s[i + 1] == "*":
            i += 2
            while i + 1 < n and not (s[i] == "*" and s[i + 1] == "/"):
                i += 1
            i += 2
            pending_space = True
            continue

        if c in " \t":
            pending_space = True
            i += 1
            continue

        if c in "\r\n":
            _append_newline(out)
            pending_space = False
            i += 1
            continue

        if pending_space and out and out[-1] not in " \n":
            out.append(" ")
        pending_space = False
        out.append(c)
        i += 1

    res = "".join(out)
    res = re.sub(r"\n[ \t]*\n", "\n", res)
    return res.strip() + "\n"

def _append_newline(out):
    while out and out[-1] in " \n":
        out.pop()
    out.append("\n")

def minify_by_ext(rel_path, data):
    lower = rel_path.lower()
    if lower.endswith(".html"):
        return minify_html(data)
    if lower.endswith(".css"):
        return minify_css(data)
    if lower.endswith(".js"):
        return minify_js(data)
    return None  # skip non-asset files

def publish_asset(dst, payload):
    # Never expose an in-place truncation or unflushed new asset to readers.
    temp = None
    try:
        with tempfile.NamedTemporaryFile(dir=os.path.dirname(dst), delete=False) as f:
            temp = f.name
            f.write(payload)
            f.flush()
            os.fsync(f.fileno())
        os.replace(temp, dst)
        temp = None
    finally:
        if temp is not None:
            os.unlink(temp)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--in", dest="in_dir", required=True)
    parser.add_argument("--out", dest="out_dir", required=True)
    parser.add_argument("--gzip", action="store_true")
    args = parser.parse_args(argv)

    in_dir = os.path.abspath(args.in_dir)
    out_dir = os.path.abspath(args.out_dir)

    if not os.path.isdir(in_dir):
        print("minify.py: input dir not found: %s" % in_dir, file=sys.stderr)
        return 1

    count = 0
    for root, dirs, files in os.walk(in_dir):
        dirs[:] = [
            name for name in dirs
            if os.path.relpath(os.path.join(root, name), in_dir).replace(os.sep, "/")
            in PRODUCTION_JS_DIRS
            and not os.path.islink(os.path.join(root, name))
            and os.path.join(root, name) != out_dir
        ]
        for name in files:
            src = os.path.join(root, name)
            rel = os.path.relpath(src, in_dir)
            asset_path = rel.replace(os.sep, "/")
            if not (asset_path in PRODUCTION_FILES or (
                asset_path.rpartition("/")[0] in PRODUCTION_JS_DIRS
                and name.endswith(".js")
            )) or os.path.islink(src):
                continue
            with open(src, "rb") as f:
                raw = f.read()
            text = raw.decode("utf-8")
            minified = minify_by_ext(rel, text)
            if minified is None:
                continue
            dst = os.path.join(out_dir, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            payload = minified.encode("utf-8")
            publish_asset(dst, payload)
            if args.gzip:
                publish_asset(dst + ".gz", gzip.compress(payload, compresslevel=9, mtime=0))
            count += 1

    print("minify.py: wrote %d asset(s) to %s" % (count, out_dir))
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
