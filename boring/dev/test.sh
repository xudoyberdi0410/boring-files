#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Runs our tests, each in an invisible KWin of its own, four at a time.
#   boring/build.sh build/prefix --tests && boring/dev/test.sh [NAME...]     all vbd*test by default
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN="${ROOT}/build/dev-program/bin"
one() {
    export STAND="test-$1"
    local dir log code
    dir="$(python3 "$2/boring/dev/stand.py" start --wait 0 -- "$3/$1")" || { echo "NO KWIN $1"; return 1; }
    log="${dir}/app.log"
    for _ in $(seq 360); do grep -q '^exit ' "${log}" 2>/dev/null && break; sleep 0.5; done
    code="$(tail -n1 "${log}" | sed -n 's/^exit //p')"
    printf '%-20s code %s  %s\n' "$1" "${code:-no answer}" "$(grep '^Totals' "${log}")"
    [[ "${code}" == 0 ]] || { cp "${log}" "$2/build/$1.log"; grep -A3 '^FAIL!' "${log}"; }
    python3 "$2/boring/dev/stand.py" stop
    [[ "${code}" == 0 ]]
}
export -f one
[[ $# -gt 0 ]] || set -- $(cd "${BIN}" && ls -d vbd*test)
printf '%s\n' "$@" | xargs -P4 -I{} bash -c 'one "$@"' _ {} "${ROOT}" "${BIN}"
