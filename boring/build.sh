#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Builds the style and the program and installs both into one prefix.
#   boring/build.sh PREFIX [--tests]     DESTDIR=FOLDER puts the files into FOLDER/PREFIX instead
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="$(realpath -m "${1:?usage: boring/build.sh PREFIX [--tests]}")"
TESTS=OFF KIND=release
if [[ "${2:-}" == --tests ]]; then TESTS=ON KIND=dev; fi
# /tmp is often kept in memory and too small for a build
export TMPDIR="${ROOT}/build/tmp"; mkdir -p "${TMPDIR}"

build() { # NAME SOURCE [CMAKE OPTIONS]
    local dir="${ROOT}/build/${KIND}-$1" source="$2"; shift 2
    cmake -S "${source}" -B "${dir}" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
        -DKDE_INSTALL_USE_QT_SYS_PATHS=OFF -DKDE_INSTALL_LIBDIR=lib "$@"
    ninja -C "${dir}"
    # A running program keeps the old libraries open: remove them, overwriting would crash it
    if [[ -z "${DESTDIR:-}" && -f "${dir}/install_manifest.txt" ]]; then
        tr '\n' '\0' < "${dir}/install_manifest.txt" | xargs -0 rm -f --
    fi
    ninja -C "${dir}" install
}
# The window decoration is only for boring/dev: install.sh leaves the frame of the windows to the system
build style "${ROOT}/boring/style" -DBUILD_QT5=OFF -DBUILD_TESTING=OFF -DWITH_DECORATIONS="${WITH_DECORATIONS:-ON}" -DWITH_KWIN_EFFECT=OFF
build program "${ROOT}" -DBUILD_TESTING="${TESTS}"

# Our strings on top of the translation of Dolphin
for po in "${ROOT}"/boring/po/*.po; do
    lang="$(basename "${po}" .po)"
    msgcat --use-first "${po}" "${ROOT}/po/${lang}/dolphin.po" |
        msgfmt -o "${DESTDIR:-}${PREFIX}/share/locale/${lang}/LC_MESSAGES/dolphin.mo" -
done
