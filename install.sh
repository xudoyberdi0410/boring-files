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

refresh() {
    if command -v update-desktop-database >/dev/null; then update-desktop-database -q "${DATA}/applications" || true; fi
    busctl --user call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus ReloadConfig >/dev/null 2>&1 || true
}

if [[ "${ACTION}" == uninstall ]]; then
    [[ -d "${OPT}" ]] || die "Not installed"
    say "Removing Boring Files"
    if [[ -e "${STATE}/default-before" ]]; then
        before="$(cat "${STATE}/default-before")"
        if [[ "$(xdg-mime query default inode/directory)" == "${ID}.desktop" && -n "${before}" ]]; then
            xdg-mime default "${before}" inode/directory
        fi
    fi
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
if [[ -d "${OPT}" ]]; then mv "${OPT}" "${OPT}.old"; fi
mv "${NEW}${OPT}" "${OPT}"
rm -rf "${OPT}.old"
echo "${THEME}" > "${STATE}/theme"

ln -sfn "${OPT}/boring-files" "${BIN}"
sed "s|^Exec=boring-files|Exec=${OPT}/boring-files|" "${OPT}/share/applications/${ID}.desktop" > "${DESKTOP}"
for icon in "${OPT}"/share/icons/hicolor/*/apps/"${ID}.png"; do
    install -Dm644 "${icon}" "${DATA}/icons/${icon#"${OPT}/share/icons/"}"
done
if command -v kwin_wayland >/dev/null || command -v kwin_x11 >/dev/null; then title_bar hide; fi

if [[ -n "${DEFAULT}" ]]; then
    [[ -e "${STATE}/default-before" ]] || xdg-mime query default inode/directory > "${STATE}/default-before"
    xdg-mime default "${ID}.desktop" inode/directory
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
