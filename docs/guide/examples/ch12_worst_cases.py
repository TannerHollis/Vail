"""Chapter 12: the worst cases of one relay pair."""
import vail

study = vail.sample("6-bus")
pair = study.pairs["RG1_SUBA_L1", "RG4_SUBB_L2"]
tried = pair.find_worst()
print(f"{len(tried)} results, the worst of each outage")


def line(row):
    out = ", ".join(o.name for o in row.outages) or "nothing"
    times = f"{row.margin_sec:8.3f} s" if row.margin_sec is not None else "         -"
    place = str(row.at).removeprefix("LINE_2_3_CKT1, ")
    return f"{row.type:8}{place:20}{out:14}{times}  {row.result}"


print("67N against 67N, 1LG, worst first:")
for row in tried:
    if row.check == ("67N", "67N") and row.type.startswith("1LG"):
        print(" ", line(row))

pair.rule_out([study.transformers[1]], note="For this example")
pair.rule_out([study.generators[1]], note="For this example")
print("Without GSU_T1 out and without UNIT_1 out:")
for row in pair.results():
    if row.check in (("*", "*"), ("67N", "67N")):
        print(" ", "any" if row.check[0] == "*" else "67N", line(row))

print("1LG at 99% of circuit 1 with GSU_T1 out:")
for at in (study.lines[1].point(99), study.lines[1].open_end("to")):
    fault = study.fault(at, "1LG", outages=[study.transformers[1]])
    print(" ", "SUBB breaker open" if fault.percent != 99 else "both breakers closed")
    for name in ("RG1_SUBA_L1", "RG4_SUBB_L2", *(["RG2_SUBB_L1"] if fault.percent == 99 else [])):
        relay = fault.relays[name]
        trip = f"{relay.fastest} in {relay.time_sec:.3f} s" if relay.operates else "no trip"
        print(f"    {name}  3I0 {relay['67N'].amps:6.0f} A  {trip}")
