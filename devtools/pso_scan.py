"""The first-launch pipeline list (docs/port/pso_precompile.md).

    python -I devtools\\pso_scan.py <command> ...

    pairs     <Data folder>                                    the pairs of shaders per family (layer 0)
    recorded  <Data folder> <f4rhi_shaders.bin | -> <cache>    a recorded cache file in terms of the game's shaders
    scan      <Data folder> <out: scan file>                   every mesh and material of the install, reduced to draws
    plan      <Data folder> <scan file> <out: f4rhi_pso_plan.bin> [--package f4rhi_shaders.bin] ...
    auto      <Data folder> <out: f4rhi_pso_plan.bin>          scan and plan in one step (what F4RHI_PSOPLAN_CMD runs)
    compare   <Data folder> <scan file> <cache> [...]          what of a recorded cache the plan has, and why not
    misses    <Data folder> <miss file> [<scan file>]          the miss file of a run with F4RHI_PSOPLAN=1, named and explained
    seen      <out: seen.tsv> <Data folder> ...                 the table of pipelines recorded play has used (for the developer)
    testblob  <Data folder> <out file>                         the package's bytecode for the offline measurement (private)

Everything these commands write is derived from the user's game files: keep it out of the repository.
"""
import importlib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

if __name__ == "__main__":
    if len(sys.argv) < 2 or sys.argv[1] not in ("pairs", "recorded", "scan", "plan", "auto", "compare", "misses", "seen", "testblob"):
        print(__doc__)
        sys.exit(2)
    module = importlib.import_module("psoscan." + sys.argv[1])
    sys.exit(module.main(sys.argv[1:]))
