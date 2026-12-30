#!/usr/bin/env python3
"""The Material 3 Expressive look for the image's own keyboard (AOSP LatinIME):
a static overlay of its Material theme's shapes, colours and icons.

    gen.py LatinIME.apk OUT_DIR   then ../themed-icons-overlay/build.sh ... OUT_DIR

"Material Light" gets the wallpaper's colours and follows the system's dark
theme; "Material Dark" is always dark. Keys change their shape while pressed.
Files refer to android: colours only (no resources of the overlay's own), so
day and night are separate files.
"""
import os
import sys
import zipfile

NS = 'xmlns:android="http://schemas.android.com/apk/res/android"'
HEAD = '<?xml version="1.0" encoding="utf-8"?>\n'
apk, out = zipfile.ZipFile(sys.argv[1]), sys.argv[2]


def write(path, data):
    path = os.path.join(out, path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else (HEAD + data).encode())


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
SHIFT = "M12,4L4,12.5h4.25V19h7.5v-6.5H20z"
ENTER = ("return", "search", "send", "done", "go", "next", "previous")


def vector(path, color, outline=False):
    paint = ('android:strokeColor="%s" android:strokeWidth="2" android:strokeLineJoin="round"'
             if outline else 'android:fillColor="%s" android:strokeColor="%s" android:strokeWidth="0.3"')
    paint = paint.replace("%s", color)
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
            item("checkable checked pressed", shape(c("tertiary_container", tone), 14)),
            item("checkable pressed", shape(pressed, 14)),
            item("checkable checked", shape(c("tertiary_container", tone), 100)),
            item("checkable", shape(func, 100)),
            item("pressed empty", shape(pressed, 100)),
            item("empty", shape("@android:color/transparent", 0)),
            item("pressed", shape(pressed, 100)),
            item("", shape(letter, 12))),
        "btn_keyboard_key_functional": selector(
            item("pressed", shape(pressed, 14)), item("", shape(func, 100))),
        "btn_keyboard_spacebar": selector(
            item("pressed", shape(pressed, 14)), item("", shape(letter, 100))),
        "btn_keyboard_key_active": shape(enter, 100, size, NS),
        "btn_keyboard_key_active_pressed": shape(enter, 14, size, NS),
        "btn_keyboard_key_popup_selected": shape(func, 100, "", NS),
        "btn_suggestion": selector(item("pressed", shape(func, 100))),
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
    d["sym_keyboard_shift"] = vector(SHIFT, c("on_secondary_container", tone), True)
    d["sym_keyboard_shift_locked"] = vector(SHIFT, c("on_secondary_container", tone))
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
        # anydpi: an overlay's file loses to a better match among the app's own,
        # and many of these are pictures for each density there
        write("res/drawable%s-anydpi/%s_lxx_%s.xml" % (night, name, theme), xml)
    write("res/values%s/colors_%s.xml" % (night, theme), colors(tone, theme))
    # the other icons (emoji tabs, ...): the keyboard's own dark ones at night
    for f in apk.namelist() if night else ():
        d, _, n = f.rpartition("/")
        tail = "_lxx_%s.png" % tone
        if d.startswith("res/drawable-xxhdpi") and n.endswith(tail) \
                and not n.endswith(".9.png") and n[:-len(tail)] not in made:
            write("res/drawable-night-xxhdpi/%s_lxx_light.png" % n[:-len(tail)], apk.read(f))

# The light theme takes the emoji key's icon from the dark one, to put it on the accent colour
for tone, night in (("light", ""), ("dark", "-night")):
    write("res/drawable%s-anydpi/sym_keyboard_smiley_lxx_dark.xml" % night, vector(ICONS["smiley"], c("on_primary", tone)))

write("AndroidManifest.xml", '''<manifest %s package="io.github.harryl0l.a17.keyboard">
    <overlay android:targetPackage="com.android.inputmethod.latin" android:isStatic="true" android:priority="1" />
    <application android:hasCode="false" />
</manifest>
''' % NS)
