#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
"""Puts the theme next to the program, so that it changes nothing else.

  boring/theme/overlay.py PROFILE PREFIX    PROFILE is made by generate.py

The program adds PREFIX/etc/xdg and PREFIX/share to its own search paths (src/vbdprefix.cpp).
Settings of the user win over etc/xdg, so the theme itself is marked with [$i]: KConfig does not let
anything override such a value. The rest are plain defaults.
"""
import re, shutil, sys
from pathlib import Path

# belongs to the session, to the trial window or to other programs
SKIP_CONFIG = {"kwinrc", "kwinrulesrc", "baloofilerc", "user-dirs.dirs", "katerc"}
SKIP_DATA = {"boringfiles", "fonts", "kwin", "kxmlgui5", "user-places.xbel", "org.kde.syntax-highlighting"}
LOCK_GROUPS = re.compile(r"Colors:|ColorEffects:|WM$|Icons$")
LOCK_KEYS = {"General": {"ColorScheme", "font", "menuFont", "toolBarFont", "smallestReadableFont", "fixed"},
             "KDE": {"widgetStyle", "ShowIconsOnPushButtons", "AnimationDurationFactor", "contrast", "frameContrast"}}


def read(path):
    groups = []
    for line in path.read_text().splitlines():
        if line.startswith("["):
            groups.append((line[1:-1], []))
        elif "=" in line:
            groups[-1][1].append(line.split("=", 1))
    return groups


def write(path, groups, head=""):
    path.write_text(head + "\n".join(f"[{g}]\n" + "".join(f"{k}={v}\n" for k, v in keys) for g, keys in groups if keys))


def main():
    profile, prefix = Path(sys.argv[1]), Path(sys.argv[2])
    cfg, share = prefix / "etc/xdg", prefix / "share"
    shutil.rmtree(cfg, ignore_errors=True)
    cfg.mkdir(parents=True)
    for f in (profile / "config").iterdir():
        if f.is_file() and f.name not in SKIP_CONFIG:
            shutil.copy(f, cfg / f.name)
    for d in (profile / "data").iterdir():
        if d.name not in SKIP_DATA and d.is_dir():
            if d.name == "icons":
                shutil.rmtree(share / "icons/vbd", ignore_errors=True)
            shutil.copytree(d, share / d.name, symlinks=True, dirs_exist_ok=True)

    toolbar, theme = [], []
    for group, keys in read(cfg / "kdeglobals"):
        if group == "Toolbar style":
            toolbar.append((group, keys))
        elif LOCK_GROUPS.match(group):
            theme.append((group + "][$i", keys))
        elif group in LOCK_KEYS:
            if group == "KDE":
                # single click is up to the user; without the keys the contrast of frames would come from their theme
                keys = [k for k in keys if k[0] != "SingleClick"] + [["contrast", "7"], ["frameContrast", "0.2"]]
            theme.append((group, [[k + "[$i]" if k in LOCK_KEYS[group] else k, v] for k, v in keys]))
        else:
            theme.append((group, keys))
    write(cfg / "kdeglobals", theme)
    # text of toolbar buttons: in boringfilesrc, or the common setting of all KDE programs would win
    dolphin = [(g, [k for k in keys if k[0] != "Version"]) for g, keys in read(cfg / "boringfilesrc")]
    write(cfg / "boringfilesrc", dolphin + toolbar)
    # [$i] in the first line: do not read ~/.config/darklyrc at all. Window frames belong to KWin, it does not see this file
    style = [(g, keys) for g, keys in read(cfg / "darklyrc") if not g.startswith("Windeco")]
    write(cfg / "darklyrc", style, "[$i]\n")


main()
