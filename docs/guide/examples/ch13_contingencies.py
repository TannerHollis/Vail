"""Chapter 13: a power flow study with contingencies, and the flow after an outage by hand."""
import vail

study = vail.sample("6-bus")
line1, line2 = study.lines[1], study.lines[2]
load = study.loads[1]

cases = study.case_studies.add("Contingencies", type="power flow")
cases.add("Normal")
cases.add_outages(study.lines)
cases.add("Summer peak", load_scale=1.2)
cases.add("Summer peak, line 1 out", load_scale=1.2, outages=[line1])

print(f"{'Contingency':25}{'losses':>8}{'lowest':>9}{'loading':>9}")
for r in cases.results():
    if r.problem:
        print(f"{r.contingency.name:25}  {r.problem}")
    else:
        print(f"{r.contingency.name:25}{r.loss_mw:8.2f}{r.lowest_pu:9.4f}{r.loading_pct:8.1f}%  {r.loaded.name}{'' if r.good else ', overloaded'}")

# By hand: what UNIT_1 has to send through the two circuits, without losses
need = sum(x.p_mw for x in study.loads) - study.generators[2].p_mw - study.inverters[1].p_mw
before, after = study.power_flow(), study.power_flow(outages=[line1])


def on(flow, line):
    return next(b for b in flow.branches if b.name == line.name)


def angle(flow):
    return flow.buses[2].angle_deg - flow.buses[3].angle_deg


def lost(flow, circuits):
    amps = abs(on(flow, line2).ends_mva[0]) / study.base_mva / flow.buses[2].v_pu
    return circuits * line2.r1_pu * amps**2 * study.base_mva


print(f"\nCircuit 2, MW:     hand {need / 2:.1f} and {need:.1f}, Vail {on(before, line2).ends_mva[0].real:.1f} and {on(after, line2).ends_mva[0].real:.1f}")
degrees = need / study.base_mva * line2.x1_pu * 57.2958
print(f"Angle, degrees:    hand {degrees / 2:.2f} and {degrees:.2f}, Vail {angle(before):.2f} and {angle(after):.2f}")
print(f"Losses, MW:        hand {lost(after, 1) - lost(before, 2):.2f} more, Vail {after.losses_mw - before.losses_mw:.2f} more")

print("\nWhat a setting does to a scaled load:")
for changes in ({}, {load: {"p_mw": 200}}):
    flow = study.power_flow(load_scale=1.2, changes=changes)
    print(f"  load at SUBB_138 {flow.buses[3].load_mw:.1f} MW at {flow.buses[3].v_pu:.4f} pu")

cases.accept()
load.update(p_mw=200)
print("\nAfter accepting, with 200 MW in the base model:")
for r in cases.results():
    if r.contingency.name in ("Normal", "LINE_2_3_CKT1 out"):
        print(f"  {r.contingency.name}")
        for change in r.changes:
            print(f"    {change}")
