"""Checks the English catalog of the client (client/src/i18n_en_*.inc).

Usage: python check_i18n.py <client/src>

- every French text passed to tr("...") / trf("...") in client/src has an English entry;
- an entry and its translation have the same placeholders ({} count, or the same {0} {1}...);
- no French text has two different translations.
Texts passed through a variable cannot be checked here: keep them in the catalog by hand.
"""

import re
import sys
from pathlib import Path

src = Path(sys.argv[1])

STRING = r'"((?:[^"\\]|\\.)*)"'
CALL = re.compile(r"\btrf?\(\s*" + STRING)
ENTRY = re.compile(r"^\s*\{\s*" + STRING + r"\s*,\s*" + STRING + r"\s*\}\s*,", re.M)
# "fr" "en" split over several string literals is not supported: one literal per side.


def unescape(s: str) -> str:
    return s.encode("utf-8").decode("unicode_escape").encode("latin-1").decode("utf-8")


def placeholders(s: str) -> list[str]:
    s = s.replace("{{", "").replace("}}", "")
    found = re.findall(r"\{(\d*)\}", s)
    if all(f == "" for f in found):
        return [""] * len(found)
    return sorted(found)


catalog: dict[str, str] = {}
problems: list[str] = []
for inc in sorted(src.glob("i18n_en_*.inc")):
    text = inc.read_text(encoding="utf-8")
    for fr, en in ENTRY.findall(text):
        fr, en = unescape(fr), unescape(en)
        if fr in catalog and catalog[fr] != en:
            problems.append(f"{inc.name}: two translations for {fr!r}: {catalog[fr]!r} / {en!r}")
        catalog.setdefault(fr, en)
        if placeholders(fr) != placeholders(en):
            problems.append(f"{inc.name}: placeholders differ: {fr!r} -> {en!r}")

used = 0
for path in sorted(list(src.glob("*.cpp")) + list(src.glob("*.hpp"))):
    if path.name.startswith("i18n"):
        continue
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        for raw in CALL.findall(line):
            fr = unescape(raw)
            key = fr.split("##", 1)[0] if "##" in fr else fr
            used += 1
            if key and key not in catalog:
                problems.append(f"{path.name}:{lineno}: no English for {key!r}")

for p in problems:
    print(p)
print(f"i18n catalog: {len(catalog)} entries, {used} calls checked, {len(problems)} problem(s)")
sys.exit(1 if problems else 0)
