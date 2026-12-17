"""Chapter 16: sets the time dial of a ground element for a time that you choose."""

import vail

study = vail.sample("6-bus")
relay = study.relays["RG1_SUBA_L1"]
element = relay.overcurrent["67N"]
fault = study.fault(study.buses["SUBB_138"], "1LG")

amps = abs(fault.relays[relay].current.residual)
multiple = amps / element.pickup_amps
print(f"{element}: pickup {element.pickup_amps:.0f} A, {element.curve}, time dial {element.time_dial}")
print(f"1LG at {fault.place}: 3I0 is {amps:.1f} A, or {multiple:.3f} times pickup")

A, B, P = 19.61, 0.491, 2.0  # the very inverse curve of IEEE C37.112
shape = A / (multiple**P - 1) + B
print(f"Time by hand {element.time_dial * shape:.3f} s, from Vail {element.time_at(amps):.3f} s")

wanted = 0.8
dial = element.dial_for(amps, wanted)
print(f"Time dial for {wanted} s by hand {wanted / shape:.3f}, from Vail {dial:.3f}")

with study.edit("Set the ground time dial"):
    element.time_dial = round(wanted / shape, 2)
print(f"With time dial {element.time_dial}: {element.time_at(amps):.3f} s")
