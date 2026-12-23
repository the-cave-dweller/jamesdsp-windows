#!/usr/bin/env python3
"""Imports icons, themes, presets and translations from RootlessJamesDSP.

usage: import_android_resources.py PATH_TO_RootlessJamesDSP

Writes ui/generated.js and ui/lang/*.json. Only the texts that the interface
names between quotes are kept. Run it again after using a new text or icon.
"""
import json
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
UI = ROOT / "ui"
ANDROID = "{http://schemas.android.com/apk/res/android}"

THEMES = {  # name in the interface: (file, prefix of the colours)
    "greenapple": "greenapple", "strawberry": "strawberry", "honey": "honey", "tealturquoise": "tealturqoise",
    "yinyang": "yinyang", "yotsuba": "yotsuba", "tidalwave": "tidalwave",
}
ROLES = {
    "primary": "primary", "onPrimary": "on-primary", "primaryContainer": "primary-container",
    "onPrimaryContainer": "on-primary-container", "secondary": "secondary", "onSecondary": "on-secondary",
    "secondaryContainer": "secondary-container", "onSecondaryContainer": "on-secondary-container",
    "tertiary": "tertiary", "onTertiary": "on-tertiary", "background": "background", "onBackground": "on-background",
    "surface": "surface", "onSurface": "on-surface", "surfaceVariant": "surface-variant",
    "onSurfaceVariant": "on-surface-variant", "outline": "outline",
}


def colour(value):
    value = value.strip().lstrip("#")
    return "#" + (value[2:] + value[:2] if len(value) == 8 else value).lower()  # Android puts alpha first


def themes(res):
    result = {}
    for theme, name in THEMES.items():
        result[theme] = {}
        for mode, folder in (("light", "values"), ("dark", "values-night")):
            found = {}
            for c in ET.parse(res / folder / f"colors_{name}.xml").getroot().iter("color"):
                role = c.get("name").split("_", 1)[-1]
                if role in ROLES and c.text and c.text.strip().startswith("#"):
                    found[ROLES[role]] = colour(c.text)
            result[theme][mode] = found
    return result


def icon(path):
    root = ET.parse(path).getroot()
    out = []

    def walk(node):
        for child in node:
            tag = child.tag
            if tag == "group":
                walk(child)
            elif tag == "path":
                alpha = child.get(ANDROID + "fillAlpha") or child.get(ANDROID + "alpha")
                rule = ' fill-rule="evenodd"' if child.get(ANDROID + "fillType") == "evenOdd" else ""
                fade = f' opacity="{float(alpha):g}"' if alpha else ""
                out.append(f'<path d="{child.get(ANDROID + "pathData")}"{fade}{rule}/>')

    walk(root)
    w, h = root.get(ANDROID + "viewportWidth"), root.get(ANDROID + "viewportHeight")
    return f'<svg viewBox="0 0 {float(w):g} {float(h):g}" aria-hidden="true">{"".join(out)}</svg>'


def text(node):
    s = "".join(node.itertext())
    s = re.sub(r"\s*\n\s*", " ", s).strip()
    if len(s) > 1 and s[0] == s[-1] == '"':
        s = s[1:-1]
    return s.replace("\\n", "\n").replace("\\'", "'").replace('\\"', '"').replace("\\@", "@")


def strings(path):
    return {n.get("name"): text(n) for n in ET.parse(path).getroot().iter("string")}


def main():
    source = pathlib.Path(sys.argv[1]) / "app/src/main"
    res = source / "res"
    code = "\n".join(p.read_text("utf8") for p in UI.glob("*.js") if p.name != "generated.js")
    named = set(re.findall(r"""['"`]([a-z][a-z0-9_]+)['"`]""", code))

    english = strings(res / "values/strings.xml")
    built = re.compile("|".join(re.findall(r"`([a-z_]+_)\$\{", code)) + "|eq_preset_")  # names put together by the code
    keep = sorted(k for k in english if k in named or built.match(k))
    languages = {"en": {k: english[k] for k in keep}}
    for folder in sorted(res.glob("values-*-r*")):
        language, region = re.fullmatch(r"values-(\w+)-r(\w+)", folder.name).groups()
        language = {"iw": "he", "in": "id", "no": "nb"}.get(language, language)
        tag = f"{language}-{region}" if language in ("pt", "zh") else language
        translated = strings(folder / "strings.xml")
        languages[tag] = {k: translated[k] for k in keep if translated.get(k) and translated[k] != english[k]}
    own = json.loads((UI / "lang/own.json").read_text("utf8")) if (UI / "lang/own.json").exists() else {}
    for tag, table in languages.items():
        table = {**table, **own.get(tag, {})}
        (UI / f"lang/{tag}.json").write_text(json.dumps(table, ensure_ascii=False, indent=0, sort_keys=True) + "\n", "utf8")

    arrays = {a.get("name"): [text(i) for i in a.iter("item")] for a in ET.parse(res / "values/arrays.xml").getroot()}
    names = [i.rsplit("/", 1)[-1] for i in arrays["equalizer_preset_modes"]]
    presets = {n: [float(v) for v in g.split(";")] for n, g in zip(names, arrays["equalizer_preset_values"])}
    icons = {}
    for path in sorted((res / "drawable").glob("ic_*.xml")):
        name = re.sub(r"^ic_(twotone_|baseline_)?|_24(dp)?$", "", path.stem)
        if name in named and (name not in icons or "twotone" in path.stem):
            icons[name] = icon(path)
    listed = {a: arrays[a] for a in ("editor_eel_keywords", "editor_eel_functions", "editor_eel_constants", "editor_predef_vars")}
    out = "// Made by scripts/import_android_resources.py from RootlessJamesDSP (GPL-3.0). Do not edit.\n"
    out += "export const ICONS = " + json.dumps(icons, indent=1) + ";\n"
    out += "export const THEMES = " + json.dumps(themes(res), indent=1) + ";\n"
    out += "export const EQ_PRESETS = " + json.dumps(presets) + ";\n"
    out += "export const EEL = " + json.dumps(listed, ensure_ascii=False) + ";\n"
    out += "export const LANGUAGES = " + json.dumps(sorted(languages)) + ";\n"
    (UI / "generated.js").write_text(out, "utf8")

    missing = {n for n in named if re.match(r"(eq|geq|peq|autoeq|filelibrary|liveprog|convolver|compander|editor|win)_", n)
               and n not in english and n not in own.get("en", {})}
    print(f"{len(keep)} texts, {len(languages)} languages, {len(icons)} icons, {len(presets)} presets")
    if missing:
        print("names without a text (they may be settings):", ", ".join(sorted(missing)))


if __name__ == "__main__":
    main()
