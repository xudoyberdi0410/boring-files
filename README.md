# Boring Files

A file manager for Linux: [KDE's Dolphin](https://apps.kde.org/dolphin/) with a new interface. Copying, network folders, the trash, tabs and split view are still Dolphin's. The windows, menus and dialogs around them are new.

![The main window in the dark theme](docs/main-dark.png)

> [!WARNING]
> **Experimental.** This is a new project with very few users. Batch rename and the dialogs for overwriting and deleting are new code, so keep backups of your files.

Boring Files is an unofficial fork of Dolphin, written mostly with Claude, an AI model. KDE does not make or support it. Please report problems [here](https://github.com/xudoyberdi0410/boring-files/issues), not to KDE.

## What is different

- **The colors of your desktop.** They change together with it, also while the program is open, and the folders get its accent color. The two themes in the pictures are there too.
- **One row on top.** The title bar, the path and the window buttons share a single row.
- **Settings without tabs inside tabs.** Nine pages in a sidebar, a search that also knows the old names from Dolphin, and no OK or Apply: a change is saved at once.
- **Menus with the common things first.** The view menu has the view, icon size, sorting and columns in one panel that stays open while you change them.
- **A quick preview.** Space shows what is in the selected file: a picture, a video, a sound, a text or a PDF. The arrow keys go to the next file, Enter opens it. Space without a selected file turns on the selection mode, as in Dolphin.
- **A toolbar you can edit directly.** Click a button to add it, drag to reorder, Ctrl+Z to undo.
- **Its own dialogs** for copying, name conflicts, deleting, renaming many files, properties, Open With, keyboard shortcuts and icons.
- **An address field with one list** of recent folders and servers.
- **Columns that stay in place** while the folder is still loading.

| | |
|---|---|
| ![Settings](docs/settings-dark.png) | ![View menu](docs/menu-light.png) |
| ![Editing the toolbar](docs/toolbar-dark.png) | ![The main window in the light theme](docs/main-light.png) |

## Install

There are no packages yet, so the script builds it from source. You need KDE Frameworks 6.25 and Qt 6.9 or newer.

On Arch Linux and its relatives:

```sh
sudo pacman -S --needed git base-devel cmake ninja extra-cmake-modules python-pillow \
    dolphin breeze-icons frameworkintegration kirigami inter-font ttf-jetbrains-mono
git clone --depth 1 https://github.com/xudoyberdi0410/boring-files
cd boring-files
./install.sh
```

It has only been tested on Arch. On other distributions, install the build dependencies of Dolphin, KDE's `frameworkintegration` and Pillow for Python.

The script installs into `~/.local/opt/boring-files` and needs no root. Boring Files has its own settings and sits next to Dolphin, which stays as it is.

| Command | |
|---|---|
| `./install.sh --theme dark` | our own dark theme, `light` for the light one, `system` to go back to the colors of your desktop |
| `./install.sh --default` | also open folders from other programs with it |
| `./install.sh --uninstall` | remove it and undo `--default` |

Without `--default`, folders keep opening in the program you use now. Boring Files is then in the list of all programs in "Open With", not among the suggested ones.

To update, run `git pull` and `./install.sh` again. After a big update of Qt or KDE the build may stop working. In that case Dolphin opens instead, and a notification tells you to run the script again.

### Outside of Plasma

It works in other desktops too. Which window buttons there are, on which side and with which icons comes from your desktop: from KWin in Plasma, and from `button-layout` and the icon theme of GNOME elsewhere. Hyprland does not minimize windows, so there you may want `gsettings set org.gnome.desktop.wm.preferences button-layout :close`. In Plasma the single row needs the default Breeze window frame. The script adds one rule to `~/.config/breezerc` that hides the title bar of this program only. With other frames you keep a normal title bar.

## How it is built

- `src/` is the master branch of Dolphin (27.03 in development, 24 December 2026) with our changes. Files that start with `vbd` are ours. The prefix is short for Very Boring Desktop, the project this comes from.
- `boring/style/` is a changed copy of the [Darkly](https://github.com/Bali10050/Darkly) widget style.
- `boring/theme/` has the colors, sizes and icons, and the script that turns them into a KDE theme.
- [`boring/README.md`](boring/README.md) explains the tools for development and how to merge a new version of Dolphin.

The telemetry that Dolphin can send to KDE is removed.

## Thanks and license

To the [Dolphin developers](README.dolphin.md) and everyone in KDE, to the authors of Darkly, and to Microsoft for the [Fluent icons](https://github.com/microsoft/fluentui-system-icons). The settings window was inspired by [@juxtopposed](https://www.youtube.com/@juxtopposed)'s redesign of VLC.

GPL-2.0-or-later, like Dolphin. Some files have other compatible licenses, each file or `REUSE.toml` names its own.
