# From one version of the game to another

Afterglow uses places inside `Fallout4.exe`. The source names them by their address in 1.10.163 (`RVA(...)`, `AT(...)`);
these scripts find the same places in 1.11.240 and write `rhi/game_table.inc`. No game code is kept here.

Set `FALLOUT4_163` and `FALLOUT4_240` to your own two programs, then:

1. `run.sh scan.py` and `run.sh match.py` read both programs and pair their functions (`*.pickle`, not kept).
2. `map.sh ADDRESS...` finds single places; `datamap.py` finds data; `settings.py` finds the game's settings by name.
3. `table.py` collects every address the source uses and writes the table. What is found by hand goes into `known.txt`
   and comes before what is found by the scripts; `cache.txt` holds what was found before.

A missing address stops the build. `notes.md`: fields and registers that moved.
