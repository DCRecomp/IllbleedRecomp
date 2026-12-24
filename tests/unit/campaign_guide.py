# SPDX-License-Identifier: MIT
"""IB16.4: the guide of the recorded campaign follows the program.

Every quoted name in the guide is a button of the campaign window, the result it promises, a file
of the installation, or a question of the game (listed here). A renamed button fails this test.
"""
from pathlib import Path
import re
import sys

root = Path(sys.argv[1])
GAME = {"Want to take a souvenir photo?", "Would you like to take a photo?", "No", "Yes"}


def problems(guide: str, window: str, campaign: str, main: str, builder: str, shortcut: str) -> list[str]:
    known = set(re.findall(r'button\(L"([^"]+)"', window)) | set(re.findall(r'return "([^"]+)";', campaign)) | GAME
    known |= {n for n in re.findall(r'L"([^"]+)"', builder) if n.endswith(".cmd")}
    out = [f"the guide names {q!r}, which does not exist" for q in re.findall(r'"([^"]+)"', guide) if q not in known]
    out += [f"the guide does not name {q!r}" for q in ("Jogar e gravar", "APROVADA", "Jogar-e-Gravar-Campanha.cmd") if f'"{q}"' not in guide]
    if '"%~dp0Illbleed.exe" --campanha' not in shortcut or 'L"--campanha"' not in main:
        out.append("the shortcut does not open the campaign window")
    out += [f"line too long: {line[:40]}" for line in guide.splitlines() if len(line) > 110]
    return out


def read(name: str) -> str:
    return (root / name).read_text(encoding="utf-8")


files = [read(n) for n in ("tools/dist/GUIA-DA-PARTIDA.txt", "app/campaign_window.cpp", "app/campaign.cpp", "app/illbleed_main.cpp",
                           "builder/builder_core.cpp", "tools/dist/Jogar-e-Gravar-Campanha.cmd")]
found = problems(*files)
# A button renamed in the window has to be noticed.
renamed = problems(files[0], files[1].replace('button(L"Jogar e gravar"', 'button(L"Jogar"'), *files[2:])
if not renamed:
    found.append("a renamed button was not noticed")
print("\n".join(found) or "campaign guide ok")
sys.exit(bool(found))
