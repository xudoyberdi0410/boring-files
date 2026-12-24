# Working on Boring Files

Everything we add to Dolphin outside of `src/` is in this folder.

| | |
|---|---|
| `build.sh PREFIX [--tests]` | builds the style and the program into `PREFIX` |
| `dev/try.sh [system\|dark\|light]` | opens the build in a window of its own, nothing is installed |
| `dev/test.sh [NAME...]` | runs our tests, each in an invisible KWin |
| `dev/stand.py` | an invisible KWin to click, type and take screenshots in |
| `dev/check-po.py` | finds strings without a translation |
| `dev/header.cpp` | a small program that checks the row with the window buttons |
| `theme/generate.py` | makes a KDE theme out of `theme/tokens.json` and `theme/icons/` |
| `theme/overlay.py` | puts that theme next to the program |

```sh
boring/build.sh build/prefix --tests
boring/dev/try.sh dark
boring/dev/test.sh
```

`stand.py` needs `kwin`, `spectacle`, `python-pywayland` and `plasma-wayland-protocols`.

## How the theme stays inside the program

The program looks for its theme next to itself (`src/vbdprefix.cpp`). It answers `getenv()` with its own search paths, but does not change the environment, so programs opened from it keep their look. Fonts, icons and the widget style are marked `[$i]` in `etc/xdg`, which means that `~/.config` cannot override them. The rest are ordinary defaults.

The themes `dark` and `light` do the same with the colors. The theme `system`, the usual one, has no colors at all, so KConfig finds those of the desktop. Colors without a role in the palette of Qt, such as `AccentFill`, are in `darklyrc` for our themes. For `system` the code takes the nearest one of the desktop, so give `styleColor()` a fallback and paint text on it with `inkOn()`.

The folders of `system` are SVG files that `generate.py` makes from our blue pictures: the shape has the class `ColorScheme-Accent`, which KIconLoader fills with the accent of the desktop, and the shadows are a picture over it. KDE takes the background of the selection as the accent, so there the selected files get a translucent background, or a folder would disappear in it.

## The single row on top

The style draws the window buttons in the toolbar (`style/kstyle/vbdheader.h`). Their order, sides and icons come from the desktop (`style/kstyle/vbdsystembuttons.h`). It also puts an invisible character, U+2800, at the end of the window title. The window frame has a rule to hide its title bar for such titles. Dialogs have no mark and keep their title bar.

## Rounded corners

A corner inside another corner is smaller by exactly the gap between them. Menus have 10px and a gap of 4px, so the highlight of an item has 6px. The values are in `radius` in `theme/tokens.json`.

## Names

`src/boringfiles.h` has the ID, the D-Bus name and the name of the settings file. The `.kcfg` files, `dolphin.qrc` and `theme/generate.py` repeat some of them. The names inside the code stay Dolphin's on purpose: renaming classes would turn every merge into conflicts.

## Merging a new version of Dolphin

```sh
git remote add upstream https://github.com/KDE/dolphin   # once
git fetch upstream
git merge upstream/master
```

We follow `master`. Do not merge the tags of a release branch such as v26.12.1: it has the same changes as other commits, and each of them conflicts.

Then put the new commit and version into `boring/dolphin-version`, build with `--tests` and run `dev/test.sh`. `vbdsettingstest`, `vbdmenustest` and `vbdtoolbartest` fail when Dolphin gets a setting or an action that our windows do not show yet. The files most likely to conflict are `settings/dolphinsettingsdialog.cpp` and `dolphinmainwindow.cpp`.

## Translations

`po/` holds only our own strings, everything else is in Dolphin's `po/`. `dev/check-po.py ru` lists what is missing, `--template` prints it ready to fill in. Languages without a file here show our strings in English.
