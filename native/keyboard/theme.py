#!/usr/bin/env python3
"""The keyboard's Material 3 Expressive look: resources that take the place of
AOSP LatinIME's Material theme.

    theme.py LatinIME/java/res OUT_RES_DIR

"Material Light" gets the wallpaper's colours and follows the system's dark
theme; "Material Dark" is always dark. Keys change their shape while pressed.
"""
import os
import shutil
import sys

NS = 'xmlns:android="http://schemas.android.com/apk/res/android"'
HEAD = '<?xml version="1.0" encoding="utf-8"?>\n'
stock, out = sys.argv[1:3]


def write(path, data):
    path = os.path.join(out, path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(HEAD + data)


def c(role, tone):
    return "@android:color/system_%s_%s" % (role, tone)


def shape(color, radius, extra="", ns=""):
    return ('<shape %s android:shape="rectangle"><solid android:color="%s"/>'
            '<corners android:radius="%sdp"/>%s</shape>' % (ns, color, radius, extra))


def item(states, body):
    return "<item %s>%s</item>" % (
        " ".join('android:state_%s="true"' % s for s in states.split()), body)


def selector(*items):
    return "<selector %s>%s</selector>" % (NS, "".join(items))


# Material Symbols' older cousins (Material Icons, Apache 2.0), 24x24
ICONS = {
    "delete": "M22,3H7c-0.69,0 -1.23,0.35 -1.59,0.88L0,12l5.41,8.11c0.36,0.53 0.9,0.89 1.59,0.89h15c1.1,0 2,-0.9 2,-2V5c0,-1.1 -0.9,-2 -2,-2zM22,19H7.07L2.4,12l4.66,-7H22v14zM10.41,17L14,13.41 17.59,17 19,15.59 15.41,12 19,8.41 17.59,7 14,10.59 10.41,7 9,8.41 12.59,12 9,15.59z",
    "return": "M19,7v4H5.83l3.58,-3.59L8,6l-6,6 6,6 1.41,-1.41L5.83,13H21V7z",
    "search": "M15.5,14h-0.79l-0.28,-0.27C15.41,12.59 16,11.11 16,9.5 16,5.91 13.09,3 9.5,3S3,5.91 3,9.5 5.91,16 9.5,16c1.61,0 3.09,-0.59 4.23,-1.57l0.27,0.28v0.79l5,4.99L20.49,19l-4.99,-5zM9.5,14C7.01,14 5,11.99 5,9.5S7.01,5 9.5,5 14,7.01 14,9.5 11.99,14 9.5,14z",
    "send": "M2.01,21L23,12 2.01,3 2,10l15,2 -15,2z",
    "done": "M9,16.17L4.83,12l-1.42,1.41L9,19 21,7l-1.41,-1.41z",
    "go": "M12,4l-1.41,1.41L16.17,11H4v2h12.17l-5.58,5.59L12,20l8,-8z",
    "next": "M12,4l-1.41,1.41L16.17,11H4v2h12.17l-5.58,5.59L12,20l8,-8z",
    "previous": "M20,11H7.83l5.59,-5.59L12,4l-8,8 8,8 1.41,-1.41L7.83,13H20v-2z",
    "smiley": "M11.99,2C6.47,2 2,6.48 2,12s4.47,10 9.99,10C17.52,22 22,17.52 22,12S17.52,2 11.99,2zM12,20c-4.42,0 -8,-3.58 -8,-8s3.58,-8 8,-8 8,3.58 8,8 -3.58,8 -8,8zM15.5,11c0.83,0 1.5,-0.67 1.5,-1.5S16.33,8 15.5,8 14,8.67 14,9.5s0.67,1.5 1.5,1.5zM8.5,11c0.83,0 1.5,-0.67 1.5,-1.5S9.33,8 8.5,8 7,8.67 7,9.5 7.67,11 8.5,11zM12,17.5c2.33,0 4.31,-1.46 5.11,-3.5H6.89c0.8,2.04 2.78,3.5 5.11,3.5z",
    "language_switch": "M11.99,2C6.47,2 2,6.48 2,12s4.47,10 9.99,10C17.52,22 22,17.52 22,12S17.52,2 11.99,2zM18.92,8h-2.95c-0.32,-1.25 -0.78,-2.45 -1.38,-3.56 1.84,0.63 3.37,1.91 4.33,3.56zM12,4.04c0.83,1.2 1.48,2.53 1.91,3.96h-3.82c0.43,-1.43 1.08,-2.76 1.91,-3.96zM4.26,14C4.1,13.36 4,12.69 4,12s0.1,-1.36 0.26,-2h3.38c-0.08,0.66 -0.14,1.32 -0.14,2s0.06,1.34 0.14,2H4.26zM5.08,16h2.95c0.32,1.25 0.78,2.45 1.38,3.56 -1.84,-0.63 -3.37,-1.9 -4.33,-3.56zM8.03,8H5.08c0.96,-1.66 2.49,-2.93 4.33,-3.56C8.81,5.55 8.35,6.75 8.03,8zM12,19.96c-0.83,-1.2 -1.48,-2.53 -1.91,-3.96h3.82c-0.43,1.43 -1.08,2.76 -1.91,3.96zM14.34,14H9.66c-0.09,-0.66 -0.16,-1.32 -0.16,-2s0.07,-1.35 0.16,-2h4.68c0.09,0.65 0.16,1.32 0.16,2s-0.07,1.34 -0.16,2zM14.59,19.56c0.6,-1.11 1.06,-2.31 1.38,-3.56h2.95c-0.96,1.65 -2.49,2.93 -4.33,3.56zM16.36,14c0.08,-0.66 0.14,-1.32 0.14,-2s-0.06,-1.34 -0.14,-2h3.38c0.16,0.64 0.26,1.31 0.26,2s-0.1,1.36 -0.26,2h-3.38z",
    "voice": "M12,14c1.66,0 2.99,-1.34 2.99,-3L15,5c0,-1.66 -1.34,-3 -3,-3S9,3.34 9,5v6c0,1.66 1.34,3 3,3zM17.3,11c0,3 -2.54,5.1 -5.3,5.1S6.7,14 6.7,11H5c0,3.41 2.72,6.23 6,6.72V21h2v-3.28c3.28,-0.48 6,-3.3 6,-6.72h-1.7z",
}
ICONS["settings"] = "M19.14,12.94c0.04,-0.3 0.06,-0.61 0.06,-0.94s-0.02,-0.64 -0.07,-0.94l2.03,-1.58c0.18,-0.14 0.23,-0.41 0.12,-0.61l-1.92,-3.32c-0.12,-0.22 -0.37,-0.29 -0.59,-0.22l-2.39,0.96c-0.5,-0.38 -1.03,-0.7 -1.62,-0.94L14.4,2.81c-0.04,-0.24 -0.24,-0.41 -0.48,-0.41h-3.84c-0.24,0 -0.43,0.17 -0.47,0.41L9.25,5.35C8.66,5.59 8.12,5.92 7.63,6.29L5.24,5.33c-0.22,-0.08 -0.47,0 -0.59,0.22L2.74,8.87C2.62,9.08 2.66,9.34 2.86,9.48l2.03,1.58C4.84,11.36 4.8,11.69 4.8,12s0.02,0.64 0.07,0.94l-2.03,1.58c-0.18,0.14 -0.23,0.41 -0.12,0.61l1.92,3.32c0.12,0.22 0.37,0.29 0.59,0.22l2.39,-0.96c0.5,0.38 1.03,0.7 1.62,0.94l0.36,2.54c0.05,0.24 0.24,0.41 0.48,0.41h3.84c0.24,0 0.44,-0.17 0.47,-0.41l0.36,-2.54c0.59,-0.24 1.13,-0.56 1.62,-0.94l2.39,0.96c0.22,0.08 0.47,0 0.59,-0.22l1.92,-3.32c0.12,-0.22 0.07,-0.47 -0.12,-0.61L19.14,12.94zM12,15.6c-1.98,0 -3.6,-1.62 -3.6,-3.6s1.62,-3.6 3.6,-3.6s3.6,1.62 3.6,3.6S13.98,15.6 12,15.6z"
CLIPBOARD = "M7,15h7v2H7zM7,11h10v2H7zM7,7h10v2H7zM19,3h-4.18C14.4,1.84 13.3,1 12,1s-2.4,0.84 -2.82,2H5C3.9,3 3,3.9 3,5v14c0,1.1 0.9,2 2,2h14c1.1,0 2,-0.9 2,-2V5C21,3.9 20.1,3 19,3zM12,2.75c0.41,0 0.75,0.34 0.75,0.75S12.41,4.25 12,4.25s-0.75,-0.34 -0.75,-0.75S11.59,2.75 12,2.75zM19,19H5V5h14V19z"
PIN = "M16,9V4h1c0.55,0 1,-0.45 1,-1s-0.45,-1 -1,-1H7C6.45,2 6,2.45 6,3s0.45,1 1,1h1v5c0,1.66 -1.34,3 -3,3v2h5.97v7l1,1l1,-1v-7H19v-2C17.34,12 16,10.66 16,9z"
TRASH = "M6,19c0,1.1 0.9,2 2,2h8c1.1,0 2,-0.9 2,-2V7H6v12zM8,9h8v10H8V9zM15.5,4l-1,-1h-5l-1,1H5v2h14V4z"
SPACE = "M4,10v4h16v-4"
# "1 2 / 3 4", drawn as lines
NUMPAD = ("M5.5,4.2L7.8,2.8V10.2M14.3,4.9C14.3,2 18.7,2 18.7,4.8C18.7,6.6 15.5,8.2 14.3,10.2H19"
          "M4.6,14.3C5.4,13 8.7,13.1 8.7,15.3C8.7,17 7,17.2 6.4,17.2C7.2,17.2 9,17.5 9,19.3"
          "C9,21.8 5,21.9 4.3,20.2M18,21.4V13.8L14,19.2H19.6")
SHIFT = "M12,4L4,12.5h4.25V19h7.5v-6.5H20z"
ENTER = ("return", "search", "send", "done", "go", "next", "previous")


def vector(path, color, outline=0):
    paint = ('android:strokeColor="%s" android:strokeWidth="%w" android:strokeLineCap="round" android:strokeLineJoin="round"'
             if outline else 'android:fillColor="%s" android:strokeColor="%s" android:strokeWidth="0.3"')
    paint = paint.replace("%s", color).replace("%w", str(outline))
    return ('<vector %s android:width="24dp" android:height="24dp" android:viewportWidth="24" '
            'android:viewportHeight="24"><path android:pathData="%s" %s/></vector>' % (NS, path, paint))


def drawables(tone):
    board, letter = c("surface_container", tone), c("surface_bright", tone)
    func, pressed, enter = c("secondary_container", tone), c("primary_container", tone), c("primary", tone)
    size = '<size android:width="58dp" android:height="50dp"/>'  # kept in proportion by the view
    d = {
        "btn_keyboard_key": selector(
            item("active pressed", shape(enter, 14, size)),
            item("active", shape(enter, 100, size)),
            item("checkable checked pressed", shape(c("tertiary_container", tone), 100)),
            item("checkable pressed", shape(pressed, 12)),
            item("checkable checked", shape(c("tertiary_container", tone), 12)),
            item("checkable", shape(func, 100)),
            item("pressed empty", shape(pressed, 100)),
            item("empty", shape("@android:color/transparent", 0)),
            item("pressed", shape(pressed, 100)),
            item("", shape(letter, 12))),
        "btn_keyboard_key_functional": selector(
            item("pressed", shape(pressed, 100)), item("", shape(func, 12))),
        "btn_keyboard_spacebar": selector(
            item("pressed", shape(pressed, 100)), item("", shape(letter, 12))),
        "btn_keyboard_key_active": shape(enter, 100, size, NS),
        "btn_keyboard_key_active_pressed": shape(enter, 14, size, NS),
        "btn_keyboard_key_popup_selected": shape(func, 100, "", NS),
        "btn_suggestion": selector(item("pressed",
            '<inset android:insetTop="4dp" android:insetBottom="4dp">%s</inset>' % shape(func, 100))),
        "btn_tool": selector(item("pressed",
            '<layer-list><item android:gravity="center" android:width="56dp" android:height="32dp">%s</item></layer-list>'
            % shape(func, 100))),
        "keyboard_background": shape(board, 0, "", NS),
        "keyboard_suggest_strip": shape(board, 0, "", NS),
        "keyboard_popup_panel_background":
            '<inset %s android:insetLeft="2dp" android:insetRight="2dp" android:insetBottom="8dp">%s</inset>' % (
                NS, shape(c("surface_container_highest", tone), 24,
                          '<padding android:left="4dp" android:right="4dp" android:top="2dp" android:bottom="2dp"/>')),
        "suggestions_strip_divider":
            '<shape %s android:shape="rectangle"><solid android:color="%s"/>'
            '<size android:width="1dp" android:height="20dp"/></shape>' % (NS, c("outline_variant", tone)),
    }
    # the letter shown above a pressed key: the view reaches down over the key,
    # and scales the letter to the width given here (none: no letter, no bubble)
    bubble = '<inset %s android:insetBottom="54dp">%s</inset>' % (
        NS, shape(pressed, 100, '<size android:width="52dp" android:height="68dp"/>'
                         '<padding android:left="6dp" android:right="6dp"/>'))
    d["keyboard_key_feedback_background"] = d["keyboard_key_feedback_more_background"] = bubble
    for name, path in ICONS.items():
        d["sym_keyboard_" + name] = vector(path, c(
            "on_primary" if name in ENTER else "on_secondary_container", tone))
    d["sym_keyboard_shift"] = vector(SHIFT, c("on_secondary_container", tone), 2)
    d["sym_keyboard_shift_locked"] = vector(SHIFT, c("on_secondary_container", tone))
    d["sym_keyboard_space"] = vector(SPACE, c("on_secondary_container", tone), 2)
    d["sym_keyboard_numpad"] = vector(NUMPAD, c("on_surface", tone), 1.6)
    d["btn_clip"] = selector(item("pressed", shape(pressed, 20)), item("", shape(letter, 12)))
    d["ic_back"] = vector(ICONS["previous"], c("on_secondary_container", tone))
    d["ic_pin"] = vector(PIN, c("on_secondary_container", tone))
    d["ic_trash"] = vector(TRASH, c("on_secondary_container", tone))
    d["ic_clipboard"] = vector(CLIPBOARD, c("on_secondary_container", tone))
    return d


def colors(tone, theme):
    roles = {
        "auto_correct_color": "primary", "typed_word_color": "on_surface",
        "suggested_word_color": "on_surface_variant", "suggested_word_background_selected": "secondary_container",
        "emoji_tab_page_indicator_background": "surface_container",
        "gesture_floating_preview_color": "primary_container", "gesture_trail_color": "primary",
        "highlight_color": "primary", "sliding_key_input_preview_color": "primary",
        "key_background": "surface_container", "key_background_pressed": "primary_container",
        "key_functional_text_color": "on_secondary_container", "key_text_color": "on_surface",
        "key_text_inactive_color": "on_surface_variant", "key_hint_letter_color": "on_surface_variant",
        "language_on_spacebar_text_color": "on_surface_variant",
    }
    return "<resources>\n%s</resources>\n" % "".join(
        '<color name="%s_lxx_%s">%s</color>\n' % (n, theme, c(r, tone)) for n, r in roles.items())


for theme, tone, night in (("light", "light", ""), ("light", "dark", "-night"), ("dark", "dark", "")):
    made = drawables(tone)
    for name, xml in made.items():
        # anydpi: preferred to the app's own pictures for each density
        write("drawable%s-anydpi/%s_lxx_%s.xml" % (night, name, theme), xml)
    write("values%s-v31/colors_%s.xml" % (night, theme), colors(tone, theme))
    # the other icons (emoji tabs, ...): the keyboard's own dark ones at night
    for f in os.listdir(stock + "/drawable-xxhdpi") if night else ():
        if f.endswith("_lxx_dark.png") and f[:-len("_lxx_dark.png")] not in made:
            to = os.path.join(out, "drawable-night-xxhdpi", f.replace("_dark.png", "_light.png"))
            os.makedirs(os.path.dirname(to), exist_ok=True)
            shutil.copyfile(os.path.join(stock, "drawable-xxhdpi", f), to)

# The light theme takes the emoji key's icon from the dark one, to put it on the accent colour
for tone, night in (("light", ""), ("dark", "-night")):
    write("drawable%s-anydpi/sym_keyboard_smiley_lxx_dark.xml" % night, vector(ICONS["smiley"], c("on_primary", tone)))
