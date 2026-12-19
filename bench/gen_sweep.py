#!/usr/bin/env python3
"""
gen_sweep.py -- Generates synthetic parameter sweep benchmark programs in Vyoma DSL.
Usage:
    python3 bench/gen_sweep.py --sats 24 --stations 5 --steps 100 > bench/sweep_benchmark.vy
"""

import argparse

def generate_program(num_sats=24, num_stations=5, num_steps=60):
    lines = []
    lines.append("// Auto-generated Vyoma DSL Parameter Sweep Benchmark")
    lines.append(f"Constellation fleet = WalkerDelta(sats: {num_sats}, planes: 4, alt: 550.0km, inc: 53.0deg);")
    lines.append("")

    stn_names = []
    for g in range(num_stations):
        # Wrap so latitude stays in [10, 90) and longitude in [-50, 180);
        # stations 0-6 keep their earlier coordinates.
        lat = 10.0 + (g * 12.0) % 80.0
        lon = -50.0 + (g * 30.0) % 230.0
        name = f"stn_{g}"
        stn_names.append(name)
        lines.append(f"GroundStation {name} = GroundStation {{")
        lines.append(f"    latitude: {lat:.2f}deg,")
        lines.append(f"    longitude: {lon:.2f}deg,")
        lines.append(f"    altitude: 100.0m,")
        lines.append(f"    min_elevation: 10.0deg,")
        lines.append(f"    label: \"station_{g}\"")
        lines.append("};")

    lines.append("")
    stn_list = ", ".join(stn_names)
    lines.append(f"GroundNetwork network = [{stn_list}];")
    lines.append(f"TimeGrid window = Epoch(\"2026-01-01T00:00:00Z\") to Epoch(\"2026-01-01T01:00:00Z\") step 60.0s;")
    lines.append("")
    lines.append("Int contact_events = 0;")
    lines.append("")
    lines.append("sweep (s in fleet, g in network) over (t in window) {")
    lines.append("    SpatialVector<Frame::ECI> sat_pos = s.position(t);")
    lines.append("    SpatialVector<Frame::ECEF> sat_ecef = sat_pos.in_frame(Frame::ECEF, t);")
    lines.append("    SpatialVector<Frame::ECEF> stn_pos = g.position();")
    lines.append("    Angle el = sat_ecef.elevation(g, t);")
    lines.append("    when (el >= g.min_elevation) {")
    lines.append("        contact_events += 1;")
    lines.append("    }")
    lines.append("}")
    lines.append("")
    lines.append("print(contact_events);")
    return "\n".join(lines)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sats", type=int, default=24)
    parser.add_argument("--stations", type=int, default=5)
    parser.add_argument("--steps", type=int, default=60)
    args = parser.parse_args()
    print(generate_program(args.sats, args.stations, args.steps))

if __name__ == "__main__":
    main()
