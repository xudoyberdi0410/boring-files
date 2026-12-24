#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Opens the build from build/prefix in a window with a KWin of its own, without installing anything.
#   boring/build.sh build/prefix && boring/dev/try.sh [system|dark|light] [CMD ARGS...]
# The settings live in build/profile-*. The files are your real ones, deleted files go to the trash of the profile.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
THEME=dark
if [[ "${1:-}" =~ ^(system|dark|light)$ ]]; then THEME="$1"; shift; fi
[[ $# -gt 0 ]] || set -- boring-files --new-window "${HOME}"
[[ -d "${ROOT}/build/prefix" ]] || { echo "First: boring/build.sh build/prefix" >&2; exit 1; }
P="${ROOT}/build/profile-${THEME}"
mkdir -p "${P}"
# A second start would rewrite the theme under the open window. -o: child processes do not inherit the lock
if [[ "${TRY_LOCKED:-}" != 1 ]]; then
    TRY_LOCKED=1 flock -n -o -E 75 "${P}.lock" "$0" "${THEME}" "$@" && exit 0 || code=$?
    [[ ${code} -ne 75 ]] || echo "A window with the ${THEME} theme is already open" >&2
    exit "${code}"
fi
python3 "${ROOT}/boring/theme/generate.py" "${P}" --theme "${THEME}" --maximize \
    --system-colors "${XDG_CONFIG_HOME:-${HOME}/.config}/kdeglobals"
printf '#!/usr/bin/env bash\nexec' > "${P}/run.sh"
printf ' %q' "$@" >> "${P}/run.sh"
chmod +x "${P}/run.sh"
exec env -u QT_STYLE_OVERRIDE -u QT_QPA_PLATFORMTHEME \
    XDG_CONFIG_HOME="${P}/config" XDG_DATA_HOME="${P}/data" XDG_CACHE_HOME="${P}/cache" XDG_STATE_HOME="${P}/state" \
    XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true KDE_SESSION_VERSION=6 QT_QPA_PLATFORM=wayland \
    PATH="${ROOT}/build/prefix/bin:${PATH}" QT_PLUGIN_PATH="${ROOT}/build/prefix/lib/plugins" \
    dbus-run-session -- kwin_wayland --no-lockscreen --socket "boring-$$" --width 1400 --height 900 \
        --exit-with-session "${P}/run.sh"
