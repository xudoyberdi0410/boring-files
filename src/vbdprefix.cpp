/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "boringfiles.h"
#include "vbdprefix.h"

#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <string>

namespace
{
struct Override {
    const char *name;
    const char *value;
    bool active;
};

// Plain data on purpose: getenv() is called long before main() and after the static destructors
Override s_overrides[] = {
    {"XDG_DATA_DIRS", nullptr, false},
    {"XDG_CONFIG_DIRS", nullptr, false},
    {"QT_PLUGIN_PATH", nullptr, false},
    {"QT_QPA_PLATFORMTHEME", nullptr, false},
    {"QT_STYLE_OVERRIDE", nullptr, false},
};

void set(const char *name, const char *value)
{
    for (Override &item : s_overrides) {
        if (!strcmp(item.name, name)) {
            item.value = value ? strdup(value) : nullptr;
            item.active = true;
        }
    }
}

void prepend(const char *name, const std::string &dir, const char *fallback)
{
    const char *old = getenv(name);
    if (!old || !*old) {
        old = fallback;
    }
    set(name, (*old ? dir + ':' + old : dir).c_str());
}
}

/*
 * Qt and KDE Frameworks ask for the search paths with getenv(), and the one in the executable wins over the one in libc.
 * Child processes get "environ", which is not touched. qputenv() would be simpler, but then every program opened from
 * Boring Files, and every shell in its terminal panel, would inherit our theme.
 */
extern "C" __attribute__((visibility("default"), used)) char *getenv(const char *name) noexcept
{
    static const auto real = reinterpret_cast<char *(*)(const char *)>(dlsym(RTLD_NEXT, "getenv"));
    for (const Override &item : s_overrides) {
        if (item.active && !strcmp(item.name, name)) {
            return const_cast<char *>(item.value);
        }
    }
    return real(name);
}

void VbdPrefix::activate()
{
    std::error_code error;
    const auto prefix = std::filesystem::read_symlink("/proc/self/exe", error).parent_path().parent_path();
    if (error || prefix == "/usr" || !std::filesystem::exists(prefix / "share/applications/" BORING_ID ".desktop", error)) {
        return; // part of the system or started from the build directory
    }

    prepend("XDG_DATA_DIRS", prefix / "share", "/usr/local/share:/usr/share");
    prepend("QT_PLUGIN_PATH", prefix / VBD_PLUGIN_DIR, "");

    if (std::filesystem::exists(prefix / "etc/xdg/kdeglobals", error)) {
        prepend("XDG_CONFIG_DIRS", prefix / "etc/xdg", "/etc/xdg");
        set("QT_QPA_PLATFORMTHEME", "kde"); // without it Qt ignores the fonts, colors and icons of KDE outside of Plasma
        set("QT_STYLE_OVERRIDE", nullptr);
    }
}
