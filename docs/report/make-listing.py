#!/usr/bin/env python3
"""Build the section 10 source listing from one commit.

Usage (from the repo root):  python3 docs/report/make-listing.py [REV]
REV defaults to HEAD; use the final main commit for the published report.
Writes docs/report/source-listing.html. Print it to PDF with any browser
(Ctrl+P, or headless Edge/Chrome --print-to-pdf).
Only committed content is listed, so local edits never leak in.
"""
import html, subprocess, sys

rev = sys.argv[1] if len(sys.argv) > 1 else "HEAD"
specs = ["src", "runtime", "CMakeLists.txt", "Makefile", "Makefile.tests",
         "tests/*.sh", "tests/*.py", "tests/reference/*.py",
         "bench/*.sh", "bench/*.py", "bench/*.cpp", "scripts"]

def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout

files = [f for f in git("ls-tree", "-r", "--name-only", rev).splitlines()
         if any(f == s or f.startswith(s.rstrip("*/") + "/") if "*" not in s
                else (f.startswith(s.split("*")[0]) and "/" not in f[len(s.split("*")[0]):]
                      and f.endswith(s.split("*")[1]))
                for s in specs)
         and not f.endswith("lex.yy.c")]
sha = git("rev-parse", "--short", rev).strip()

parts, total = [], 0
for f in files:
    lines = git("show", f"{rev}:{f}").splitlines()
    total += len(lines)
    body = "\n".join(f'<span class="n">{i:5d}</span>  {html.escape(l)}' for i, l in enumerate(lines, 1))
    parts.append(f'<h2 id="{html.escape(f)}">{html.escape(f)} <small>({len(lines)} lines)</small></h2><pre>{body}</pre>')

toc = "".join(f'<li><a href="#{html.escape(f)}">{html.escape(f)}</a></li>' for f in files)
page = f"""<!doctype html><html><head><meta charset="utf-8"><title>Vyoma source listing ({sha})</title>
<style>body{{font-family:Arial,sans-serif;margin:24px}} pre{{font:9pt 'Courier New',monospace;white-space:pre-wrap;word-break:break-all}}
h2{{font-size:12pt;border-bottom:1px solid #999;page-break-before:always}} .n{{color:#888}} ol{{columns:2;font-size:9pt}}</style></head>
<body><h1>Vyoma: complete source listing</h1><p>Commit {sha}: {len(files)} files, {total} lines. Generated files (flex/bison output, TableGen .inc) are not listed.</p>
<ol>{toc}</ol>{''.join(parts)}</body></html>"""
open("docs/report/source-listing.html", "w").write(page)
print(f"{sha}: {len(files)} files, {total} lines -> docs/report/source-listing.html")
