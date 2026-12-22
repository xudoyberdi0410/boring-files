#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compares boring/po/LANG.po with the strings in the files we changed.

  boring/dev/check-po.py [LANG]             ru by default
  boring/dev/check-po.py [LANG] --template  strings without a translation, ready to paste into LANG.po

A translation may be in po/LANG/dolphin.po, which comes from Dolphin, or in boring/po/LANG.po.
Prints missing, unused and broken strings and returns 1 if there are any.
"""
import argparse, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REV = (ROOT / "boring/dolphin-version").read_text().split()[0]  # the commit of Dolphin we are based on
KEYWORDS = [f"{pre}{name}:{args}" for pre in ("", "k", "kl", "x", "kx", "klx") for name, args in
            (("i18n", "1"), ("i18nc", "1c,2"), ("i18np", "1,2"), ("i18ncp", "1c,2,3"))]
KEYWORDS += [f"{pre}{name}:{args}" for pre in ("", "x") for name, args in
             (("i18nd", "2"), ("i18ndc", "2c,3"), ("i18ndp", "2,3"), ("i18ndcp", "2c,3,4"))]


def run(*cmd, **kw):
    return subprocess.run(cmd, check=True, capture_output=True, text=True, **kw).stdout


def parse(text):
    """{(context, string): (plural, [translations], flags, where)}"""
    out = {}
    text = run("msgcat", "--no-wrap", "--force-po", "-", input=text) if text.strip() else ""
    for block in text.split("\n\n"):
        field, where, flags = {}, [], ""
        for line in block.splitlines():
            if line.startswith("#:"):
                where += line[2:].split()
            elif line.startswith("#,"):
                flags += line[2:]
            elif m := re.match(r'(msg\w+(?:\[\d\])?) "(.*)"$', line):
                last = m[1]
                field[last] = m[2]
            elif line.startswith('"'):
                field[last] += line[1:-1]
        if field.get("msgid"):
            strs = [v for k, v in field.items() if k.startswith("msgstr")]
            out[field.get("msgctxt", ""), field["msgid"]] = (field.get("msgid_plural"), strs, flags, where)
    return out


def sources(src):
    """Strings of the files that differ from Dolphin."""
    names = run("git", "-C", str(src), "diff", "--name-only", "--diff-filter=d", REV, "--", "src").split("\n")
    names += run("git", "-C", str(src), "ls-files", "-o", "--exclude-standard", "--", "src").split("\n")
    names = sorted({n for n in names if n and "/tests/" not in n})
    if not names:
        sys.exit(f"{src}: no changed files")
    with tempfile.TemporaryDirectory() as tmp:
        # texts of .rc and .ui files become calls, as extractrc does it
        rc = Path(tmp, "rc.cpp")
        with rc.open("w") as f:
            for n in (n for n in names if n.endswith((".rc", ".ui"))):
                for ctx, s in re.findall(r'<(?:text|string)(?:\s+(?:context|comment)="([^"]*)")?[^>]*>([^<]+)<', (src / n).read_text()):
                    s = s.replace("&amp;", "&").replace('"', '\\"')
                    f.write(f'i18nc("{ctx}", "{s}");\n' if ctx else f'i18n("{s}");\n')
        pot = run("xgettext", "--from-code=UTF-8", "-C", "--kde", "-k", *(f"-k{k}" for k in KEYWORDS), "-o", "-", str(rc),
                  *(n for n in names if n.endswith((".cpp", ".h"))), cwd=src)
    return parse(pot)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("lang", nargs="?", default="ru")
    ap.add_argument("--template", action="store_true")
    a = ap.parse_args()
    po = ROOT / f"boring/po/{a.lang}.po"
    used = sources(ROOT)
    stock_text = run("git", "-C", str(ROOT), "show", f"{REV}:po/{a.lang}/dolphin.po")
    stock, ours = parse(stock_text), parse(po.read_text())
    done = lambda e: e and "fuzzy" not in e[2] and all(e[1])
    missing = {k: e for k, e in used.items() if not done(ours.get(k)) and not done(stock.get(k))}

    if a.template:
        for (ctx, s), (plural, *_, where) in missing.items():
            print(f"#: {' '.join(where)}", *([f'msgctxt "{ctx}"'] if ctx else []), f'msgid "{s}"',
                  *([f'msgid_plural "{plural}"', *(f'msgstr[{i}] ""' for i in range(4))] if plural else ['msgstr ""']), "", sep="\n")
        return

    problems = []
    for (ctx, s), e in missing.items():
        problems.append(f"missing: {s!r} [{ctx}] {e[3][0]}")
    for k, (plural, strs, *_) in ours.items():
        if k not in used:
            problems.append(f"unused: {k[1]!r} [{k[0]}]")
        elif done(stock.get(k)) and stock[k][1] == strs:
            problems.append(f"already in Dolphin: {k[1]!r} [{k[0]}]")
        elif used[k][0] != plural:
            problems.append(f"other plural form: {k[1]!r} [{k[0]}]")
        args = set(re.findall(r"%\d", k[1] + (plural or "")))
        for t in filter(None, strs):
            # the form for exactly one number may leave it out
            if set(re.findall(r"%\d", t)) - args or (args - set(re.findall(r"%\d", t)) and not (plural and t is strs[-1])):
                problems.append(f"other %1, %2: {k[1]!r} -> {t!r}")
    forms = lambda text: re.search(r"Plural-Forms:.*?;.*?;", text.replace('"\n"', ""), re.S)[0]
    if forms(stock_text) != forms(po.read_text()):
        problems.append(f"Plural-Forms differ from po/{a.lang}/dolphin.po")
    bad = subprocess.run(["msgfmt", "--check", "-o", "/dev/null", str(po)], capture_output=True, text=True)
    if bad.returncode:
        problems.append(bad.stderr.strip())
    print(*problems, sep="\n", end="\n" if problems else "")
    print(f"{len(used)} strings in changed files, {len(ours)} translations of our own, {len(problems)} problems")
    sys.exit(bool(problems))


main()
