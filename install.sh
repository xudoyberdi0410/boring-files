#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Builds Boring Files and installs it for the current user, next to Dolphin. No root needed.
#   ./install.sh                       install or update
#   ./install.sh --theme dark|light    choose the theme (dark at first, then the last one)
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
        --theme) THEME="${2:-}"; [[ "${THEME}" == dark || "${THEME}" == light ]] || die "Theme: dark or light"; shift ;;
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

# folders take|forget: --default and its undo in mimeapps.list. We go in front of the earlier default in the same line
# (ours.desktop;earlier.desktop), so taking us out again leaves exactly what was there, or what was chosen since.
# Not with xdg-mime: it drops the earlier default, cannot remove an entry, and in Plasma may replace a symlink by a file.
folders() {
    python3 - "$1" "${CONFIG}" "${DATA}/applications" "${ID}.desktop" "${STATE}" <<'PY'
import os, re, sys
from pathlib import Path
action, config, data, ours, state = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4], Path(sys.argv[5])
main, header = config / "mimeapps.list", "[Default Applications]"
added = state / "default-added"  # exists when we had to add the header (section) or the whole file (file)
before = state / "default-before"  # written by older versions of this script, which replaced the line
line = re.compile(r"(?m)^(inode/directory[ \t]*=[ \t]*)(.*)(\n|\Z)")

def read(path):
    return path.read_bytes().decode(errors="surrogateescape") if path.exists() else ""

def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.encode(errors="surrogateescape"))  # keeps a symlink

def defaults(text, change):
    parts = re.split(r"(?m)^(?=\[)", text)
    return "".join(change(p) if p.startswith(header) else p for p in parts)

def without(m):
    apps = m[2].split(";")
    left = [a for a in apps if a.strip() != ours]
    if left == apps:
        return m[0]
    return m[1] + ";".join(left) + m[3] if "".join(left).strip() else ""

def in_front(m):
    return m[1] + ours + (";" + m[2] if m[2].strip() else "") + m[3]

def forget(path):
    old = text = read(path)
    if path == main and before.exists():
        earlier = before.read_text().strip()
        fresh = f"\n{header}\ninode/directory={ours}\n"  # xdg-mime found no file: the earlier default is one of the system
        if earlier and earlier != ours and text != fresh:
            text = defaults(text, lambda p: line.sub(lambda m: m[0].replace(ours, earlier), p))
        elif ours in text:
            added.write_text("section" if path.is_symlink() else "file")  # a guess, an empty file is of no use
        before.unlink()
    text = line.sub(without, text)
    if text == old:
        return
    if path == main and added.exists():
        text = defaults(text, lambda p: p if p[len(header):].strip() else p[len(header):].removeprefix("\n"))
        if added.read_text() == "file" and not text.strip():
            path.resolve().unlink()
            return
    write(path, text)

def take(path):
    text = read(path)
    if any(line.search(p) for p in re.split(r"(?m)^(?=\[)", text) if p.startswith(header)):
        write(path, defaults(text, lambda p: line.sub(in_front, p)))
    elif path == main:
        if not re.search(r"(?m)^\[Default Applications\]", text):
            added.write_text("section" if path.exists() else "file")
            text = f"{header}\n{text}"
        write(path, re.sub(r"(?m)^\[Default Applications\].*", lambda m: f"{m[0]}\ninode/directory={ours}", text, count=1))

try:
    for path in [*config.glob("*mimeapps.list"), *data.glob("*mimeapps.list")]:
        forget(path)
    if action == "take":
        # A list for this desktop only, such as hyprland-mimeapps.list, wins over the common one
        for desktop in filter(None, os.environ.get("XDG_CURRENT_DESKTOP", "").lower().split(":")):
            take(config / f"{desktop}-mimeapps.list")
        take(main)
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

THEME="${THEME:-$(cat "${STATE}/theme" 2>/dev/null || echo dark)}"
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
# A program in the home folder that names inode/directory comes before those of the system and becomes the default by
# itself where nothing else is set, in Hyprland for example. So it is only named after --default. Until then Open With has
# us in the list of all programs. Setting the old program as the default instead would also override the one of Plasma.
mime=()
if [[ -z "${DEFAULT}" && ! -e "${SERVICE}" ]]; then mime=(-e '/^MimeType=/d'); fi
sed -e "s|^Exec=boring-files|Exec=${OPT}/boring-files|" "${mime[@]}" "${OPT}/share/applications/${ID}.desktop" > "${DESKTOP}"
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
