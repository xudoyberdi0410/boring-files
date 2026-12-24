#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
"""Builds the theme from tokens.json and icons/.

  boring/theme/generate.py PROFILE --theme system|dark|light

PROFILE is a folder of its own (config/, data/), the real ~/.config and ~/.local are not touched.
"system" leaves out all colors: the program then finds those of the desktop, and the terminal panel looks like Konsole.
"""
import argparse, base64, io, json, os, re, shutil
from pathlib import Path
from PIL import Image

HERE = Path(__file__).resolve().parent
ICONS = HERE / "icons/files"
BREEZE = Path("/usr/share/icons/breeze")


def rgb(c):
    return ",".join(str(int(c[i:i + 2], 16)) for i in (1, 3, 5))


def scheme(p, name):
    fg = {
        "ForegroundNormal": p["textPrimary"], "ForegroundInactive": p["textSecondary"],
        "ForegroundActive": p["accent"], "ForegroundLink": p["textLink"], "ForegroundVisited": p["textLink"],
        "ForegroundNegative": p["danger"], "ForegroundNeutral": p["warning"], "ForegroundPositive": p["success"],
        "DecorationFocus": p["accent"], "DecorationHover": p["accentHover"],
    }
    sets = {  # color set of KDE: (background, alternate background)
        "Window": ("bgBase", "bgSurface"), "View": ("bgSurface", "bgSurface"),
        "Button": ("bgElevated", "bgActive"), "Header": ("bgBase", "bgBase"),
        "Header][Inactive": ("bgBase", "bgBase"), "Tooltip": ("bgElevated", "bgSurface"),
        "Complementary": ("bgBase", "bgSurface"), "Selection": ("bgSelected", "bgSelected"),
    }
    out = [f"[General]\nName={name}\nColorScheme={name.replace(' ', '')}\n"]
    for s, (bg, alt) in sets.items():
        lines = {"BackgroundNormal": p[bg], "BackgroundAlternate": p[alt], **fg}
        out.append(f"[Colors:{s}]\n" + "".join(f"{k}={rgb(v)}\n" for k, v in lines.items()))
    out.append("[WM]\n" + "".join(f"{k}={rgb(p[v])}\n" for k, v in {
        "activeBackground": "bgBase", "activeForeground": "textPrimary", "activeBlend": "textPrimary",
        "inactiveBackground": "bgBase", "inactiveForeground": "textSecondary", "inactiveBlend": "textSecondary"}.items()))
    out.append("[ColorEffects:Disabled]\nColorAmount=0\nColorEffect=0\nContrastAmount=0.55\nContrastEffect=1\n"
               "IntensityAmount=0\nIntensityEffect=0\n\n[ColorEffects:Inactive]\nEnable=false\n")
    return "\n".join(out)


PLACES = {
    "folder": "folder inode-directory folder-open", "folder-home": "user-home folder-home",
    "folder-desktop": "user-desktop folder-desktop", "folder-documents": "folder-documents folder-document folder-text",
    "folder-downloads": "folder-downloads folder-download", "folder-pictures": "folder-pictures folder-images folder-image",
    "folder-music": "folder-music folder-sound", "folder-videos": "folder-videos folder-video",
    "trash": "user-trash", "trash-full": "user-trash-full",
    "computer": "computer", "drive-internal": "drive-harddisk drive-harddisk-root",
    "drive-usb": "drive-removable-media drive-removable-media-usb drive-removable-media-usb-pendrive",
    "drive-network": "folder-network folder-remote network-server network-workgroup",
}
# colored folders to choose from: our folder in another tone (hue 0..255, saturation, value)
FOLDER_COLORS = {
    "red": (0, .95, 1), "orange": (15, 1, 1), "yellow": (29, 1, 1), "green": (92, .8, .86), "cyan": (126, .95, .92),
    "blue": (158, 1, .92), "violet": (190, .8, 1), "brown": (16, .7, .72), "grey": (150, .12, .82),
}
FOLDER_ACCENT = (90, 171, 236)  # the middle of its front side
OFFICE = re.compile(r"office|opendocument|msword|ms-|vnd\.|spreadsheet|presentation|kword|kspread|kpresenter")
ARCHIVE = re.compile(r"zip|tar|compress|rar|7z|archive|package|rpm|deb|xz|lzma|bzip|gzip|cpio|stuffit|arj|lha|ace|zstd")
CODE = re.compile(r"^text-(x-(?!generic|readme|log|copying|authors|install|changelog|credits)|css|html|xml|rust|vnd)|"
                  r"^application-(json|xml|javascript|x-(php|perl|python|ruby|shellscript|yaml|toml|javascript|sharedlib))")


def mime_icon(name):
    """Which of our icons a file type gets; None keeps the one of Breeze."""
    if name in ("unknown", "application-octet-stream", "none"):
        return "file-unknown"
    if OFFICE.search(name):
        return None
    if "pdf" in name:
        return "file-pdf"
    for prefix in ("audio", "video", "image"):
        if name.startswith(prefix + "-"):
            return "file-" + prefix
    if name in ("application-x-executable", "application-x-executable-script"):
        return "file-executable"
    if CODE.search(name):
        return "file-code"
    if name.startswith("text-"):
        return "file-text"
    if ARCHIVE.search(name):
        return "file-archive"
    return None


FLUENT = {
    "arrow-left": "go-previous", "arrow-right": "go-next", "arrow-up": "go-up", "arrow-down": "go-down",
    "home": "go-home", "arrow-clockwise": "view-refresh", "search": "search edit-find system-search",
    "list": "view-list-tree", "table": "view-list-details", "grid": "view-list-icons", "text-bullet-list": "view-list-text",
    "more-horizontal": "application-menu open-menu overflow-menu", "copy": "edit-copy", "cut": "edit-cut",
    "clipboard-paste": "edit-paste", "arrow-undo": "edit-undo", "arrow-redo": "edit-redo", "add": "list-add",
    "delete": "edit-delete trash-empty", "subtract": "list-remove", "backspace": "edit-clear-locationbar-rtl edit-clear-locationbar-ltr edit-clear",
    "dismiss": "window-close tab-close dialog-close dialog-cancel",
    "save": "document-save", "save-as": "document-save-as",
    "chevron-right": "go-next-symbolic", "chevron-left": "go-previous-symbolic",
    "chevron-up": "go-up-symbolic", "chevron-down": "go-down-symbolic", "edit": "document-edit", "rename": "edit-rename", "settings": "configure settings-configure",
    "filter": "view-filter", "eye": "view-visible", "eye-off": "view-hidden hint", "folder-add": "folder-new",
    "folder-open": "document-open document-open-folder", "document-add": "document-new",
    "window": "window-new", "split-vertical": "view-split-left-right view-left-new view-right-new",
    "select-all-on": "edit-select-all", "zoom-in": "zoom-in", "zoom-out": "zoom-out", "print": "document-print",
    "share": "document-share", "info": "documentinfo help-about document-properties", "question-circle": "help-contents help-contextual",
    "bookmark": "bookmarks bookmark-new", "arrow-sort": "view-sort", "options": "view-more-horizontal-symbolic view-choose",
    "link": "insert-link link", "history": "document-open-recent view-history", "star": "favorite",
    "panel-left": "sidebar-show-symbolic view-sidetree", "checkmark": "dialog-ok dialog-ok-apply", "lock-closed": "object-locked",
    "document-search": "document-preview", "play": "media-playback-start",
    "document-copy": "edit-duplicate",
    "tag": "tag",
    "open": "system-run document-open-with",
    "archive": "archive-insert folder-stash",
    "arrow-export": "archive-extract document-export",
    "more-vertical": "view-more-symbolic",
    "window-console": "vbd-terminal",  # not utilities-terminal: that is the icon of Konsole itself
    "multiselect-ltr": "edit-select quickwizard",
    "zoom-fit": "zoom-original zoom-fit-best",
    "image": "view-preview",
    "calendar-ltr": "view-calendar view-calendar-day",
    "arrow-swap": "swap-panels",
    "dismiss-circle": "process-stop",
    "heart": "help-donate",
    "bug": "tools-report-bug",
    "person-swap": "system-switch-user",
    "keyboard": "configure-shortcuts",
    "wrench": "configure-toolbars",
    "select-all-off": "edit-select-none edit-select-invert",
    "lock-open": "object-unlocked",
    "text-description": "description",
    "folder-arrow-right": "edit-move kuick-move",
    "pin": "window-pin",
    "pin-off": "window-unpin",
    "bookmark-multiple": "bookmarks-organize",
    "arrow-collapse-all": "vbd-hide-section",
    "text-case-title": "format-text-superscript character-set",
    "table-simple": "view-group",
    "layout-column-three": "view-file-columns",
    "add-square": "tab-new",
    "link-square": "edit-copy-path",
    "document-arrow-up": "document-import",
    # our own drawings: where the text of toolbar buttons goes
    **{f"vbd-label-{n}": f"vbd-label-{n}" for n in ("none", "beside", "below", "only")},
    # window "Toolbar buttons": a line and an empty space
    "vbd-toolbar-line": "vbd-toolbar-line", "vbd-toolbar-space": "vbd-toolbar-space",
    "navigation": "show-menu",
    "arrow-counterclockwise": "view-restore edit-reset document-revert edit-clear-history",
}


# message bar above the files, filled icons
MESSAGES = {"info": "info", "done": "checkmark-circle", "warning": "warning", "error": "error-circle"}


# sidebar: icon name -> Fluent icon; the active item gets the filled one
SIDEBAR = {
    "home": "home", "desktop": "desktop", "documents": "document", "downloads": "arrow-download", "music": "music-note-2",
    "pictures": "image", "videos": "video", "trash": "delete", "network": "globe", "recent": "clock",
    "recent-folders": "folder-open", "drive": "hard-drive", "folder": "folder",
}


def fluent_file(name):
    path = HERE / f"icons/lines/{name}.svg"
    return path if path.exists() else None


def line_icons(dst):
    """Line icons of buttons and menus. The class ColorScheme-Text gives them the text color of the theme."""
    n = 0
    for sub, box in (("actions-16", "0 0 16 16"), ("actions-22", "-1.5 -1.5 19 19")):
        (dst / sub).mkdir()
        jobs = [(f"{src}-16-regular", names) for src, names in FLUENT.items()]
        jobs += [(f"{src}-16-{kind}", f"vbd-place-{name}{end}") for name, src in SIDEBAR.items()
                 for kind, end in (("regular", ""), ("filled", "-filled"))]
        jobs += [(f"{src}-16-filled", f"vbd-message-{name}") for name, src in MESSAGES.items()]
        for src, names in jobs:
            f = fluent_file(src)
            if not f:
                continue
            body = re.search(r"<svg[^>]*>(.*)</svg>", f.read_text(), re.S).group(1)
            svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{sub[-2:]}" height="{sub[-2:]}" viewBox="{box}">'
                   '<style type="text/css" id="current-color-scheme">.ColorScheme-Text{color:#e6e6e6;}</style>'
                   f'<g class="ColorScheme-Text" fill="currentColor">{body}</g></svg>')
            for name in names.split():
                (dst / sub / f"{name}.svg").write_text(svg)
                n += 1
    return n // 2


def editor_theme(data, p, name, theme):
    d = json.loads((HERE / f"editor/breeze-{theme}.theme").read_text())
    d["metadata"]["name"] = name
    d["editor-colors"].update({
        "BackgroundColor": p["bgSurface"], "IconBorder": p["bgSurface"], "Separator": p["bgSurface"],
        "CurrentLine": p["bgHover"], "LineNumbers": p["textMuted"], "CurrentLineNumber": p["textPrimary"],
        "IndentationLine": p["border"], "WordWrapMarker": p["border"], "TextSelection": p["bgSelected"],
        "TemplateBackground": p["bgElevated"]})
    write(data / f"org.kde.syntax-highlighting/themes/{name.replace(' ', '')}.theme", json.dumps(d, indent=1))


def mix(a, b, part):
    """Color between a and b: part=0 gives a, 1 gives b."""
    return "#" + "".join(f"{round(int(a[i:i + 2], 16) * (1 - part) + int(b[i:i + 2], 16) * part):02x}" for i in (1, 3, 5))


def terminal_profile(data, p, name, font):
    """The terminal panel (F4). Only boringfilesrc points to the profile, Konsole itself stays as it is."""
    dark = name == "VBD Dark"
    # usual and bright color; black and white stay visible on the background
    ansi = [(p["textDisabled"], p["textMuted"]) if dark else (p["textPrimary"], p["textMuted"])]
    ansi += [(c, mix(c, p["textPrimary"], 0.25)) for c in (
        p["danger"], p["success"], p["warning"], p["textLink"], p["chartRam"], p["chartNetDown"])]
    ansi += [(p["materialTextSecondary"], "#ffffff") if dark else (p["textMuted"], p["textSecondary"])]
    bg, fg = p["bgSurface"], p["textPrimary"]
    colors = {"Background": bg, "BackgroundFaint": bg, "BackgroundIntense": bg,
              "Foreground": fg, "ForegroundFaint": p["textSecondary"], "ForegroundIntense": fg}
    for i, (usual, bright) in enumerate(ansi):
        colors |= {f"Color{i}": usual, f"Color{i}Faint": mix(usual, bg, 0.35), f"Color{i}Intense": bright}
    file = name.replace(" ", "")
    write(data / f"konsole/{file}.colorscheme", f"[General]\nDescription={name}\nOpacity=1\nBlur=false\n\n"
          + "\n".join(f"[{k}]\nColor={rgb(v)}\n" for k, v in colors.items()))
    # the panel draws the padding around the text and rounds the corners
    write(data / f"konsole/{file}.profile", f"[General]\nName={name}\nParent=FALLBACK/\nTerminalMargin=4\nShowTerminalSizeHint=false\n\n"
          f"[Appearance]\nColorScheme={file}\nFont={font}\nLineSpacing=2\n\n[Scrolling]\nHighlightScrolledLines=false\n")
    return file


def tinted(image, hue, saturation, value):
    alpha = image.convert("RGBA").getchannel("A")
    _, s, v = image.convert("RGB").convert("HSV").split()
    out = Image.merge("HSV", (Image.new("L", image.size, hue), s.point(lambda x: min(255, round(x * saturation))),
                              v.point(lambda x: round(x * value)))).convert("RGB")
    out.putalpha(alpha)
    return out


def without_accent(pixel):
    """Splits a color of our blue folder into the accent and a gray over it: the opacity of the gray and how light it is."""
    dot = lambda a, b: sum(x * y for x, y in zip(a, b))
    color, accent = [c / 255 for c in pixel], [c / 255 for c in FOLDER_ACCENT]
    middle, accent_middle = sum(color) / 3, sum(accent) / 3
    hue = [c - accent_middle for c in accent]
    part = min(1, max(0, dot([c - middle for c in color], hue) / dot(hue, hue)))
    gray = middle - part * accent_middle
    if gray < 0:  # darker than any gray can make it: black
        part, gray = min(1, dot(color, accent) / dot(accent, accent)), 0
    elif gray > 1 - part:  # the same with white
        light = [1 - c for c in accent]
        part = min(1, dot([1 - c for c in color], light) / dot(light, light))
        gray = 1 - part
    return 1 - part, gray / (1 - part) if part < 1 else 0


def accent_folder(image):
    """Our folder as an SVG in the accent color of the desktop: KIconLoader puts it into the class ColorScheme-Accent, also
    when it changes. The shape has that color, and the shadows, lights and paper are a picture over it."""
    image = image.convert("RGBA")
    w, h = image.size
    pixels, known = image.load(), {}
    over, shape = Image.new("RGBA", image.size), {}  # shape: opacity -> rows of pixels
    for y in range(h):
        row = []
        for x in range(w):
            *color, alpha = pixels[x, y]
            color, alpha = tuple(color), alpha / 255
            if color not in known:
                known[color] = without_accent(color)
            opacity, gray = known[color]
            over.putpixel((x, y), (round(gray * 255),) * 3 + (round(opacity * alpha * 255),))
            # together both layers are as transparent as the pixel was. 32 steps are enough for the edge
            row.append(round(alpha * (1 - opacity) / (1 - opacity * alpha) * 32) if opacity * alpha < 1 else 32)
        start = 0
        for x in range(1, w + 1):
            if x == w or row[x] != row[start]:
                shape.setdefault(row[start], []).append(f"M{start} {y}h{x - start}v1h{start - x}z")
                start = x
    shape.pop(0, None)
    png = io.BytesIO()
    over.save(png, "PNG", optimize=True)
    paths = "".join(f'<path fill-opacity="{step / 32:g}" d="{"".join(rows)}"/>' for step, rows in shape.items())
    return (f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{w}" height="{h}" '
            f'viewBox="0 0 {w} {h}"><style type="text/css" id="current-color-scheme">.ColorScheme-Accent{{color:#5aabec;}}</style>'
            f'<g class="ColorScheme-Accent" fill="currentColor">{paths}</g><image width="{w}" height="{h}" '
            f'xlink:href="data:image/png;base64,{base64.b64encode(png.getvalue()).decode()}"/></svg>')


def system_colors(path):
    """The colors in a kdeglobals file, for the trial windows: they do not see the settings of the desktop."""
    groups = re.split(r"(?m)^(?=\[)", path.read_text()) if path.exists() else []
    return "\n".join(g.strip() + "\n" for g in groups if re.match(r"\[(Colors:|ColorEffects:|WM\])", g))


def icon_theme(dst, base, accent=False):
    """With accent the folders have the accent color of the desktop, otherwise they are blue."""
    links = {n: src for src, names in PLACES.items() for n in names.split()}
    names = {f.stem for d in (BREEZE / "mimetypes").iterdir() for f in d.glob("*.svg") if "symbolic" not in f.stem}
    names |= {"text-plain", "text-x-generic", "text-markdown", "application-toml", "application-json"}
    for n in names:
        src = "file-code" if n in ("application-toml", "application-json") else mime_icon(n)
        if src:
            links[n] = src
    sizes = [16, 22, 24, 32, 48, 64, 128, 256]
    shutil.rmtree(dst, ignore_errors=True)
    for s in sizes:
        d = dst / str(s)
        d.mkdir(parents=True)
        for src in set(links.values()):
            real = d / f"vbd-{src}.png"
            if (ICONS / str(s) / f"{src}.png").exists():
                shutil.copy(ICONS / str(s) / f"{src}.png", real)
            else:
                Image.open(ICONS / "48" / f"{src}.png").resize((s, s), Image.LANCZOS).save(real)
        for color, tone in FOLDER_COLORS.items():
            tinted(Image.open(d / "vbd-folder.png"), *tone).save(d / f"folder-{color}.png")
        folders = {src for src in links.values() if accent and re.match("folder(-|$)", src)}
        for src in folders:
            (d / f"vbd-{src}.svg").write_text(accent_folder(Image.open(d / f"vbd-{src}.png")))
            (d / f"vbd-{src}.png").unlink()
        for n, src in links.items():
            end = "svg" if src in folders else "png"
            (d / f"{n}.{end}").symlink_to(f"vbd-{src}.{end}")
    # the small office icons of Breeze are thin outlines, unreadable on dark: take the big colored ones
    for f in (BREEZE / "mimetypes/64").glob("*.svg"):
        if f.stem not in links and OFFICE.search(f.stem):
            for s in (16, 22, 24, 32, 48):
                (dst / str(s) / f.name).symlink_to(f)
    lines = line_icons(dst)
    (dst / "index.theme").write_text(
        f"[Icon Theme]\nName=VBD\nComment=Boring Files\nInherits={base},hicolor\nFollowsColorScheme=true\n"
        f"Directories=actions-16,actions-22,{','.join(map(str, sizes))}\n\n"
        "[actions-16]\nSize=16\nType=Fixed\nContext=Actions\n\n"
        "[actions-22]\nSize=22\nMinSize=20\nMaxSize=64\nType=Scalable\nContext=Actions\n\n"
        + "\n".join(f"[{s}]\nSize={s}\nType=Fixed\nContext=Places\n" for s in sizes))
    return len(links) + lines


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)


def main():
    a = argparse.ArgumentParser()
    a.add_argument("profile", type=Path)
    a.add_argument("--theme", choices=("system", "dark", "light"), default="dark")
    a.add_argument("--system-colors", type=Path, metavar="KDEGLOBALS", help="with --theme system: copy the colors of this file")
    a.add_argument("--maximize", action="store_true")
    a = a.parse_args()
    t = json.loads((HERE / "tokens.json").read_text())
    p, r, ty = t["themes"].get(a.theme), t["radius"], t["typography"]  # p is None for "system"
    cfg, data = a.profile / "config", a.profile / "data"
    name = "VBD " + a.theme.capitalize()
    file = name.replace(" ", "")
    if p:
        colors = scheme(p, name)
        write(data / f"color-schemes/{file}.colors", colors)
        colors = colors.split("\n", 4)[4]
    else:
        colors = system_colors(a.system_colors) if a.system_colors else ""
    n = icon_theme(data / "icons/vbd", "breeze-dark" if a.theme == "dark" else "breeze", accent=not p)

    font = lambda px, w=400, fam=ty["fontUi"]: f"{fam},{px * 0.75:g},-1,5,{w},0,0,0,0,0,0,0,0,0,0,1"
    body, small = ty["sizesPx"]["body"], ty["sizesPx"]["caption"]
    general = ("[General]\n" + (f"ColorScheme={file}\n" if p else "") + f"font={font(body)}\nmenuFont={font(body)}\n"
               f"toolBarFont={font(body)}\nsmallestReadableFont={font(small)}\n"
               f"fixed={font(body, fam=ty['fontMono'])}\n\n")
    write(cfg / "kdeglobals", general + colors +
          "\n[KDE]\nwidgetStyle=Darkly\nShowIconsOnPushButtons=false\nSingleClick=false\nAnimationDurationFactor=0.5\n\n[Icons]\nTheme=vbd\n\n"
          "[Toolbar style]\nToolButtonStyle=NoText\nToolButtonStyleOtherToolbars=NoText\n\n"
          + (f"[WM]\nactiveFont={font(body, 500)}\n" if p else ""))
    write(cfg / "darklyrc",
          f"[Common]\nCornerRadius={r['control']}\nShadowSize=ShadowLarge\nShadowStrength=160\nFloatingTitlebar=false\n\n"
          f"[Style]\nAnimationsDuration={t['motion']['fastMs']}\nFloatingTitlebar=false\n"
          "WidgetDrawShadow=false\nTabBarDrawCenteredTabs=false\nTabBarTabExpandFullWidth=false\n"
          "ViewDrawFocusIndicator=false\nViewDrawTreeBranchLines=false\nDolphinAltRowOpacity=0\nDisableDolphinUrlNavigatorBackground=false\n\n"
          f"[Windeco]\nOtherCornerRadius={r['window'] // 2}\n"  # KWin doubles it on Wayland
          "OutlineEnabled=true\n"
          "TitleAlignment=AlignLeft\nButtonSize=ButtonDefault\nDrawBackgroundGradient=false\n"
          "DrawHighlight=true\nDrawTitleBarSeparator=false\n\n"
          # one row: the style draws the window buttons in the toolbar and marks the window title with U+2800
          "[VBD]\nHeaderApps=boringfiles\n"
          # the palette of Qt has no roles for these colors. Without them the program takes the nearest ones of the desktop
          + (f"AccentFill={rgb(p['accentFill'])}\nBorderFocus={rgb(p['borderFocus'])}\nDangerFill={rgb(p['dangerFill'])}\n" if p else "") +
          f"RadiusCard={r['card']}\nRadiusPopover={r['popover']}\n\n"
          "[Windeco Exception 0]\nEnabled=true\nExceptionType=ExceptionWindowTitle\nExceptionPattern=\u2800\n"
          "HideTitleBar=true\nMask=0\n")
    write(cfg / "kwinrc",
          "[org.kde.kdecoration2]\nlibrary=org.kde.darkly\ntheme=Darkly\nButtonsOnLeft=\nButtonsOnRight=IAX\n"
          "BorderSizeAuto=false\nBorderSize=None\n"
          + ("\n[Plugins]\nvbd-tryEnabled=true\n" if a.maximize else ""))
    # without a profile of ours the terminal panel uses the one of Konsole
    terminal = f"[Desktop Entry]\nDefaultProfile={terminal_profile(data, p, name, font(body, fam=ty['fontMono']))}.profile\n\n" if p else ""
    # thumbnails only for pictures and videos: folders, text and PDF turn into mush at 24px
    previews = ["ffmpegthumbs", "imagethumbnail", "jpegthumbnail", "rawthumbnail", "svgthumbnail"]
    write(cfg / "boringfilesrc",
          "[General]\nVersion=199\nGlobalViewProps=true\nShowFullPath=false\nShowStatusBar=FullWidth\n"
          "ShowZoomSlider=false\nRememberOpenedTabs=false\nShowSelectionToggle=false\nDynamicView=false\n\n"
          "[DetailsMode]\nIconSize=24\nPreviewSize=24\nLeftPadding=8\nRightPadding=18\nExpandableFolders=false\n\n"
          "[CompactMode]\nIconSize=24\nPreviewSize=24\n\n[ColumnsMode]\nIconSize=24\nPreviewSize=24\nMinContentColumnWidth=220\n\n"
          "[IconsMode]\nIconSize=64\nPreviewSize=96\n\n"
          f"[PreviewSettings]\nPlugins={','.join(previews)}\n\n"
          "[MainWindow]\nMenuBar=Disabled\nToolBarsMovable=Disabled\n\n[PlacesPanel]\nIconSize=16\n\n"
          + terminal +
          "[KFileDialog Settings]\nPlaces Icons Auto-resize=false\nPlaces Icons Static Size=16\n")
    # menu items that are only noise: five equal "folder colors", activities, tags without a file index
    off = ("setfoldericonitemaction", "kactivitymanagerd_fileitem_linking_plugin", "tagsfileitemaction", "slideshowfileitemaction")
    write(cfg / "kservicemenurc", "[Show]\n" + "".join(f"{k}=false\n" for k in off))
    write(data / "boringfiles/view_properties/global/.directory",
          "[Dolphin]\nViewMode=1\nVersion=4\nTimestamp=2099,1,1,0,0,0\nVisibleRoles=Details_text,Details_modificationtime,"
          "Details_size,Details_type,CustomizedDetails\nPreviewsShown=true\n\n[Settings]\nHiddenFilesShown=false\n")
    # "New file": the kind of document instead of "LibreOffice Calc ..."
    for ext, label, ru in (("odt", "Document", "Документ"), ("ods", "Spreadsheet", "Таблица"),
                           ("odp", "Presentation", "Презентация"), ("odg", "Drawing", "Рисунок")):
        src = Path(f"/usr/share/templates/soffice.{ext}.desktop")
        if src.exists():
            icon = re.search(r"^Icon=(.*)$", src.read_text(), re.M).group(1)
            write(data / f"templates/{src.name}", f"[Desktop Entry]\nVersion=1.0\nType=Link\nName={label}\nName[ru]={ru}\n"
                  f"Comment=Name of the new {label.lower()}:\nComment[ru]=Имя нового файла:\nIcon={icon}\nURL=/usr/share/templates/.source/soffice.{ext}\n")
    write(cfg / "baloofilerc", "[Basic Settings]\nIndexing-Enabled=false\n")
    dirs = Path(os.path.expanduser("~/.config/user-dirs.dirs"))
    if dirs.exists():
        # when Downloads points to the home folder, the home folder gets grouped by date
        write(cfg / "user-dirs.dirs", re.sub(r'(XDG_DOWNLOAD_DIR=)"\$HOME/?"', r'\1"$HOME/Downloads"', dirs.read_text()))
    # the bookmark of Downloads is written once with the profile: repair it if it points to the home folder
    places = data / "user-places.xbel"
    if places.exists():
        home = Path.home().as_uri()
        old = places.read_text()
        new = re.sub(rf'(<bookmark href="){re.escape(home)}/?("[^>]*>\s*<title>Downloads</title>)', rf"\g<1>{home}/Downloads\g<2>", old)
        if new != old:
            places.write_text(new)
    if p:
        editor_theme(data, p, name, a.theme)
        write(cfg / "katerc", "[KTextEditor Renderer]\nAuto Color Theme Selection=false\n"
              f"Color Theme={name}\nText Font={font(body, fam=ty['fontMono'])}\n")
    # in the small trial window the program takes all the space, but its dialogs do not:
    # a rule of KWin cannot tell them apart, a dialog is a normal window for it on Wayland
    (cfg / "kwinrulesrc").unlink(missing_ok=True)
    if a.maximize:
        script = data / "kwin/scripts/vbd-try"
        write(script / "metadata.json", json.dumps({
            "KPlugin": {"Id": "vbd-try", "Name": "VBD try"}, "KPackageStructure": "KWin/Script",
            "X-Plasma-API": "javascript", "X-Plasma-MainScript": "code/main.js"}))
        write(script / "contents/code/main.js",
              "workspace.windowAdded.connect(w => { if (w.normalWindow && !w.transient && w.maximizable) w.setMaximize(true, true); });\n")
    fonts = Path(os.path.expanduser("~/.local/share/fonts"))
    if fonts.exists() and not (data / "fonts").exists():
        (data / "fonts").symlink_to(fonts)
    write(a.profile / "state/boringfilesstaterc", "[State]\n" + "".join(
        f"{scr} screen: {k}={v}\n" for scr in ("1920x1080", "1 screens", "2 screens") for k, v in (("Width", 1280), ("Height", 800)))
        .replace("screens screen", "screens"))
    print(f"{name}: {n} icon names -> {a.profile}")


main()
