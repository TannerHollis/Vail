"""Chapter 16: an N-1 study. Takes each branch out in turn, and lists the worst outages."""

import vail

study = vail.sample("14-bus")
rows, unsolved = [], []
for branch in [None, *study.lines, *study.transformers]:
    name = branch.name if branch else "(nothing)"
    try:
        flow = study.power_flow(outages=[branch] if branch else [])
    except vail.StudyError as error:
        unsolved.append(f"{name}: {str(error).splitlines()[-1].strip()}")
        continue
    if not flow.converged:
        unsolved.append(f"{name}: no solution")
        continue
    low = min(flow.buses, key=lambda b: b.v_pu)
    full = max(flow.branches, key=lambda b: b.loading_pct or 0)
    rows.append((name, flow.losses_mw, low.v_pu, low.name, full.loading_pct, full.name))

table = vail.Table(("out", "losses_mw", "lowest_pu", "at", "loading_pct", "on"), rows)
print(table.sort("loading_pct", descending=True).to_text(rows=8))
print(f"\n{len(rows)} solved. Without a solution:", *unsolved or ["none"], sep="\n  ")
