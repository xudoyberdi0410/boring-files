#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Builds Boring Files and installs it for the current user, next to Dolphin. No root needed.
#   ./install.sh                       install or update
#   ./install.sh --theme system|dark|light    the colors of the desktop or our own (system at first, then the last one)
#   ./install.sh --default             also open folders with it from other programs
#   ./install.sh --uninstall           remove it and undo --default
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ID=io.github.xudoyberdi0410.boringfiles
CONFIG="${XDG_CONFIG_HOME:-${HOME}/.config}"
DATA="${XDG_DATA_HOME:-${HOME}/.local/share}"
STATE="${XDG_STATE_HOME:-${HOME}/.local/state}/boring-files" # what was there before us
OPT="${HOME}/.local/opt/boring-files"
BIN="${HOME}/.local/bin/boring-files"
DESKTOP="${DATA}/applications/${ID}.desktop"
SERVICE="${DATA}/dbus-1/services/${ID}.FileManager1.service"
MARK=$'\u2800' # at the end of the window title, tells the frame of KWin to hide its title bar
LOG="${ROOT}/build/install.log"

die() { echo "$*" >&2; exit 1; }
say() { echo "== $*"; }
usage() { sed -n '5,9s/^# \?//p' "${BASH_SOURCE[0]}"; }

ACTION=install THEME="" DEFAULT=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --uninstall) ACTION=uninstall ;;
        --default) DEFAULT=1 ;;
        --theme) THEME="${2:-}"; [[ "${THEME}" =~ ^(system|dark|light)$ ]] || die "Theme: system, dark or light"; shift ;;
        -h|--help) usage; exit ;;
        *) usage >&2; exit 2 ;;
    esac
    shift
done
[[ ${EUID} -ne 0 ]] || die "Run it as yourself, not as root"

# title_bar hide|show: Breeze, the usual frame of Plasma, would draw a title bar above our own window buttons.
# The exception only matches windows with our mark in the title.
title_bar() {
    python3 - "$1" "${CONFIG}/breezerc" "${MARK}" "${STATE}/title-bar" <<'PY'
import re, sys
from pathlib import Path
action, path, mark, added = sys.argv[1], Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
old = path.read_text() if path.exists() else ""
parts = re.split(r"(?m)^(?=\[)", old)
exceptions = [p for p in parts if p.startswith("[Windeco Exception ")]
ours = [p for p in exceptions if f"ExceptionPattern={mark}\n" in p + "\n"]
if action == "hide" and not ours:
    exceptions.append(f"[Windeco Exception 0]\nEnabled=true\nExceptionPattern={mark}\nExceptionType=ExceptionWindowTitle\n"
                      "HideTitleBar=true\nMask=0\n")
    added.touch()
elif action == "show" and ours and added.exists():
    exceptions = [p for p in exceptions if p not in ours]
    added.unlink()
else:
    sys.exit()
# Breeze stops reading at the first gap in the numbers
exceptions = [re.sub(r"\d+", str(i), p, count=1) for i, p in enumerate(exceptions)]
blocks = [p for p in parts if not p.startswith("[Windeco Exception ")] + exceptions
new = "\n\n".join(b.strip("\n") for b in blocks if b.strip()) + "\n"
if new.strip():
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(new)
else:
    path.unlink()
PY
    busctl --user call org.kde.KWin /KWin org.kde.KWin reconfigure >/dev/null 2>&1 || true
}

# folders take|forget: makes us the default program for folders in mimeapps.list, or takes that back.
#
# We go in front of the earlier default in the same line (ours.desktop;earlier.desktop). Taking us out again leaves
# exactly what was there before, or what the user has chosen since.
#
# xdg-mime cannot do that: it drops the earlier default, has no way to remove an entry, and in Plasma it may replace a
# symlink by a file.
folders() {
    python3 - "$1" "${CONFIG}" "${DATA}/applications" "${ID}.desktop" "${STATE}" <<'PY'
import os, re, sys
from pathlib import Path

action, ours = sys.argv[1], sys.argv[4]
config, data, state = Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[5])

SECTION = "[Default Applications]"
# Three groups: "inode/directory=", the programs, the end of the line
FOLDER_LINE = re.compile(r"(?m)^(inode/directory[ \t]*=[ \t]*)(.*)(\n|\Z)")

common_list = config / "mimeapps.list"
# What we had to add to the common list: "section", or "file" when there was no list at all
added = state / "default-added"
# The earlier default, from older versions of this script: they replaced the line
replaced = state / "default-before"

def read(path):
    return path.read_bytes().decode(errors="surrogateescape") if path.exists() else ""

def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.encode(errors="surrogateescape"))  # keeps a symlink

def sections(text):
    return re.split(r"(?m)^(?=\[)", text)

def change_defaults(text, change):
    return "".join(change(s) if s.startswith(SECTION) else s for s in sections(text))

def without_us(line):
    start, programs, end = line.groups()
    before = programs.split(";")
    after = [p for p in before if p.strip() != ours]
    if after == before:
        return line[0]
    return start + ";".join(after) + end if "".join(after).strip() else ""

def with_us_first(line):
    start, programs, end = line.groups()
    return start + ours + (";" + programs if programs.strip() else "") + end

def without_empty_section(section):
    content = section.removeprefix(SECTION)
    return section if content.strip() else content.removeprefix("\n")

def undo_older_version(text):
    earlier = replaced.read_text().strip()
    # xdg-mime has made the whole file: the earlier default came from the system and needs no line
    made_by_xdg_mime = text == f"\n{SECTION}\ninode/directory={ours}\n"
    if earlier and earlier != ours and not made_by_xdg_mime:
        put_back = lambda line: line[0].replace(ours, earlier)
        text = change_defaults(text, lambda section: FOLDER_LINE.sub(put_back, section))
    elif ours in text:
        # That version did not write down what it had added, so this is a guess: an empty file is of no use
        added.write_text("section" if common_list.is_symlink() else "file")
    replaced.unlink()
    return text

def forget(path):
    old = text = read(path)
    if path == common_list and replaced.exists():
        text = undo_older_version(text)
    text = FOLDER_LINE.sub(without_us, text)
    if text == old:
        return
    if path == common_list and added.exists():
        text = change_defaults(text, without_empty_section)
        if added.read_text() == "file" and not text.strip():
            path.resolve().unlink()
            return
    write(path, text)

def take(path):
    text = read(path)
    if any(FOLDER_LINE.search(s) for s in sections(text) if s.startswith(SECTION)):
        write(path, change_defaults(text, lambda section: FOLDER_LINE.sub(with_us_first, section)))
    elif path == common_list:  # a list for one desktop only is left alone when it says nothing about folders
        if not re.search(r"(?m)^\[Default Applications\]", text):
            added.write_text("section" if path.exists() else "file")
            text = f"{SECTION}\n{text}"
        add_line = lambda header: f"{header[0]}\ninode/directory={ours}"
        write(path, re.sub(r"(?m)^\[Default Applications\].*", add_line, text, count=1))

try:
    for path in [*config.glob("*mimeapps.list"), *data.glob("*mimeapps.list")]:
        forget(path)
    if action == "take":
        # A list for this desktop only, such as hyprland-mimeapps.list, wins over the common one
        for desktop in filter(None, os.environ.get("XDG_CURRENT_DESKTOP", "").lower().split(":")):
            take(config / f"{desktop}-mimeapps.list")
        take(common_list)
except OSError as error:
    print(f"   The default program for folders could not be changed: {error}", file=sys.stderr)
PY
}

refresh() {
    if command -v update-desktop-database >/dev/null; then update-desktop-database -q "${DATA}/applications" || true; fi
    busctl --user call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus ReloadConfig >/dev/null 2>&1 || true
}

if [[ "${ACTION}" == uninstall ]]; then
    [[ -d "${OPT}" ]] || die "Not installed"
    say "Removing Boring Files"
    folders forget
    if [[ -e "${STATE}/title-bar" ]]; then title_bar show; fi
    rm -f "${BIN}" "${DESKTOP}" "${SERVICE}" "${DATA}"/icons/hicolor/*/apps/"${ID}.png"
    rm -rf "${OPT}" "${STATE}"
    refresh
    echo "Done. Your settings are still in ${CONFIG}/boringfilesrc and ${DATA}/boringfiles"
    exit
fi

for tool in cmake ninja python3 msgcat msgfmt; do
    command -v "${tool}" >/dev/null || die "${tool} is missing, see \"Install\" in README.md"
done
python3 -c 'import PIL' 2>/dev/null || die "Pillow for Python is missing, see \"Install\" in README.md"
[[ -d /usr/share/icons/breeze ]] || die "The Breeze icons are missing, see \"Install\" in README.md"
if [[ -e "${BIN}" && ! -L "${BIN}" ]]; then die "${BIN} is not ours, move it away first"; fi

THEME="${THEME:-$(cat "${STATE}/theme" 2>/dev/null || echo system)}"
NEW="${OPT}.new" WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}" "${NEW}"' EXIT
rm -rf "${NEW}"

say "Building, takes a few minutes the first time (log: ${LOG})"
mkdir -p "${ROOT}/build"
WITH_DECORATIONS=OFF DESTDIR="${NEW}" "${ROOT}/boring/build.sh" "${OPT}" > "${LOG}" 2>&1 ||
    { tail -n 30 "${LOG}" >&2; die "The build failed, nothing was changed"; }
python3 "${ROOT}/boring/theme/generate.py" "${WORK}/profile" --theme "${THEME}" >/dev/null
python3 "${ROOT}/boring/theme/overlay.py" "${WORK}/profile" "${NEW}${OPT}"

libs="$(LD_LIBRARY_PATH="${NEW}${OPT}/lib" ldd "${NEW}${OPT}/bin/boring-files" |
    awk '/libQt6(Core|Widgets)\.so|libKF6(KIOWidgets|XmlGui)\.so/ {print $3}' | sort -u | tr '\n' ' ')"
cat > "${NEW}${OPT}/boring-files" <<SH
#!/bin/sh
# Starts Boring Files. When an update of the system broke it, opens the file manager of the system instead.
dir=\$(dirname "\$(readlink -f "\$0")")
libs=\$(stat -L -c '%n %Y %s' ${libs}2>&1)
if [ "\$libs" != "\$(cat "\$dir/checked" 2>/dev/null)" ]; then
    if ldd -r "\$dir/bin/boring-files" "\$dir"/lib/plugins/styles/*.so 2>&1 | grep -qE 'not found|undefined symbol'; then
        command -v notify-send >/dev/null &&
            notify-send -a 'Boring Files' 'Boring Files has to be rebuilt' 'The system was updated. Run install.sh again.'
        command -v dolphin >/dev/null && exec dolphin "\$@"
        exit 1
    fi
    printf '%s\n' "\$libs" > "\$dir/checked"
fi
exec "\$dir/bin/boring-files" "\$@"
SH
chmod +x "${NEW}${OPT}/boring-files"
QT_QPA_PLATFORM=offscreen LD_LIBRARY_PATH="${NEW}${OPT}/lib" "${NEW}${OPT}/bin/boring-files" --version >/dev/null ||
    die "The program does not start, nothing was changed"

say "Installing into ${OPT}"
mkdir -p "${STATE}" "$(dirname "${BIN}")" "$(dirname "${DESKTOP}")"
# Open windows keep using the old files, so the folder is swapped as a whole
rm -rf "${OPT}.old"
if [[ -d "${OPT}" ]]; then
    mv "${OPT}" "${OPT}.old"
else
    folders forget # older versions of this script left an entry behind when they were removed
fi
mv "${NEW}${OPT}" "${OPT}"
rm -rf "${OPT}.old"
echo "${THEME}" > "${STATE}/theme"

ln -sfn "${OPT}/boring-files" "${BIN}"
# Without --default the menu entry does not say that it opens folders. Programs in the home folder come before those of the
# system, so where no default is set (in Hyprland, for example) we would become it unasked. "Open With" still has us in the
# list of all programs. Setting the old program as the default would not help: that also overrides the one of Plasma.
hide_mime=()
if [[ -z "${DEFAULT}" && ! -e "${SERVICE}" ]]; then hide_mime=(-e '/^MimeType=/d'); fi
sed -e "s|^Exec=boring-files|Exec=${OPT}/boring-files|" "${hide_mime[@]}" "${OPT}/share/applications/${ID}.desktop" > "${DESKTOP}"
for icon in "${OPT}"/share/icons/hicolor/*/apps/"${ID}.png"; do
    install -Dm644 "${icon}" "${DATA}/icons/${icon#"${OPT}/share/icons/"}"
done
if command -v kwin_wayland >/dev/null || command -v kwin_x11 >/dev/null; then title_bar hide; fi

if [[ -n "${DEFAULT}" ]]; then
    folders take
    mkdir -p "$(dirname "${SERVICE}")"
    printf '[D-BUS Service]\nName=org.freedesktop.FileManager1\nExec=%s --daemon\n' "${OPT}/boring-files" > "${SERVICE}"
elif [[ -e "${SERVICE}" ]]; then
    DEFAULT=1 # chosen earlier
fi
refresh

if command -v fc-list >/dev/null; then
    for font in Inter "JetBrains Mono"; do
        [[ -n "$(fc-list "${font}")" ]] || echo "   The font ${font} is not installed. It works without, but looks different."
    done
fi
[[ "$(command -v boring-files)" == "${BIN}" ]] || echo "   ${HOME}/.local/bin is not in PATH: start it from the menu or with ${BIN}"
echo "Done. Start \"Boring Files\" from the menu."
[[ -n "${DEFAULT}" ]] || echo "To open folders with it from other programs: ./install.sh --default"
echo "To remove it: ./install.sh --uninstall"
