"""Chapter 16: ranks buses by fault level, and checks what that says about their voltage."""

import vail

study = vail.sample("6-bus")
base = study.power_flow(tap_changers=False)
rows = []
for bus in study.buses:
    level = study.fault(bus, "3LG", inverters=False).mva
    with study.edit("Try"):
        extra = study.shunts.add(bus, b_mvar=10)
    after = study.power_flow(tap_changers=False).buses[bus].v_pu
    extra.remove()
    rows.append((bus.name, bus.type, level, 100 * 10 / level, 100 * (after - base.buses[bus].v_pu)))

table = vail.Table(("bus", "type", "fault_mva", "rule_pct", "flow_pct"), rows)
print(table.sort("fault_mva").to_text())
