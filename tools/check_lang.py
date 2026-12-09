"""Checks the translations in res/SKSE/Plugins/InsectsAroundLights/lang against the texts the menu shows.

The English texts are the keys: the string literals in Menu.cpp except ImGui ids, number formats and file names, the
light kinds (Settings.h kSourceNames) and the reasons the status line gives (Insects.cpp a_why / why / PublishStatus).
Reports keys missing from a language file, keys the code no longer uses and broken {} placeholders.
usage: python check_lang.py [--keys]   (--keys: print the keys as a json template)
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
LANG_DIR = ROOT / "res" / "SKSE" / "Plugins" / "InsectsAroundLights" / "lang"
LANGUAGES = ["french", "german", "italian", "spanish", "polish", "russian", "japanese", "chinese", "chinese_simplified",
             "ukrainian", "portuguese_brazil", "korean", "turkish"]
LIT = r'"((?:[^"\\]|\\.)*)"'
NOT_TEXT = {"Insects Around Lights", "SKSEMenuFramework.h", "Menu.h", "Insects.h", "Lang.h", "Settings.h", "(?)", "%s",
            "%.2fx", "%.2f", "%d:00", "%.0f", "{}###{}", "{}/{}", "{} x {}", "auto", "RenameSection",
            "SKSE Menu Framework is not installed: no menu (defaults are used, {} still works)",
            "SKSE Menu Framework {} found, page added"}


def literals(text):
    text = re.sub(r"//[^\n]*", "", text)
    out = []
    for m in re.findall(LIT, text):
        out.append(m.encode("latin-1", "backslashreplace").decode("unicode_escape").encode("latin-1").decode("utf-8"))
    return out


def code_keys():
    keys = []
    menu = (SRC / "Menu.cpp").read_text(encoding="utf-8")
    # adjacent literals ("a" \n "b") are one text
    menu = re.sub(r'"\s*\n\s*"', "", menu)
    keys += [k for k in literals(menu) if k not in NOT_TEXT]
    settings = (SRC / "Settings.h").read_text(encoding="utf-8")
    names = re.search(r"kSourceNames\{(.*?)\};", settings, re.S).group(1)
    keys += literals(names)
    insects = (SRC / "Insects.cpp").read_text(encoding="utf-8")
    keys += re.findall(r'(?:a_why|\bwhy) = "([^"]+)"', insects)
    keys += re.findall(r'PublishStatus\("([^"]+)"\)', insects)
    seen, out = set(), []
    for k in keys:
        if k not in seen:
            seen.add(k)
            out.append(k)
    return out


def placeholders(text):
    return sorted(re.findall(r"\{[^{}]*\}", text))


def main():
    keys = code_keys()
    if "--keys" in sys.argv:
        print(json.dumps({k: "" for k in keys}, ensure_ascii=False, indent=2))
        return
    problems = 0
    for lang in LANGUAGES:
        path = LANG_DIR / f"{lang}.json"
        if not path.exists():
            print(f"{lang}: MISSING FILE")
            problems += 1
            continue
        table = json.loads(path.read_text(encoding="utf-8"))
        missing = [k for k in keys if not table.get(k)]
        unused = [k for k in table if k not in keys]
        broken = [k for k in keys if table.get(k) and placeholders(table[k]) != placeholders(k)]
        for k in missing:
            print(f"{lang}: missing {k!r}")
        for k in unused:
            print(f"{lang}: unused {k!r}")
        for k in broken:
            print(f"{lang}: placeholders differ {k!r}")
        problems += len(missing) + len(unused) + len(broken)
    print(f"{len(keys)} keys, {len(LANGUAGES)} languages, {problems} problems")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
