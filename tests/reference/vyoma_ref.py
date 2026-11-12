#!/usr/bin/env python3
"""Independent numeric reference for Vyoma programs.

Pure Python (no compiler code): two-body Kepler propagation, ECI to ECEF
rotation (GMST), WGS84 station position and elevation. With --vyoma it
compiles small Vyoma programs, runs them and compares the printed numbers
with this reference.

  python3 tests/reference/vyoma_ref.py                         # print reference values
  python3 tests/reference/vyoma_ref.py --vyoma build-backend/vyoma
"""
import argparse
import math
import os
import subprocess
import sys
import tempfile

MU_EARTH = 3.986004418e14            # m^3 / s^2
WGS84_A = 6378137.0                  # m
WGS84_F = 1.0 / 298.257223563
WGS84_E2 = WGS84_F * (2.0 - WGS84_F)
GMST_J2000_DEG = 280.46061837
GMST_DEG_PER_DAY = 360.98564736629
DEG = math.pi / 180.0


def epoch_seconds(iso):
    """Seconds since J2000, using the runtime's calendar rule
    (365-day years plus one day every 4 years, 30-day months)."""
    date, time = iso.rstrip("Z").split("T")
    year, month, day = (int(x) for x in date.split("-"))
    hour, minute, sec = time.split(":")
    days = (year - 2000) * 365 + int((year - 2000) / 4) + (month - 1) * 30 + (day - 1)
    return days * 86400.0 + (int(hour) - 12) * 3600.0 + int(minute) * 60.0 + float(sec)


def keplerian(a, e, i, raan, argp, nu):
    """Orbit elements (SI, radians) with mean anomaly at t0 = 0."""
    E = math.atan2(math.sqrt(1.0 - e * e) * math.sin(nu), e + math.cos(nu))
    return dict(a=a, e=e, i=i, raan=raan, argp=argp, M0=E - e * math.sin(E), t0=0.0)


def solve_kepler(M, e):
    E = M if e < 0.8 else math.pi
    for _ in range(100):
        step = (E - e * math.sin(E) - M) / (1.0 - e * math.cos(E))
        E -= step
        if abs(step) < 1e-15:
            break
    return E


def state(orbit, t):
    """ECI position (m) and velocity (m/s) at epoch t (seconds since J2000)."""
    a, e = orbit["a"], orbit["e"]
    n = math.sqrt(MU_EARTH / a ** 3)
    M = math.fmod(orbit["M0"] + n * (t - orbit["t0"]), 2.0 * math.pi)
    E = solve_kepler(M, e)
    root = math.sqrt(1.0 - e * e)
    r_pf = (a * (math.cos(E) - e), a * root * math.sin(E))
    k = n * a / (1.0 - e * math.cos(E))
    v_pf = (-k * math.sin(E), k * root * math.cos(E))
    ci, si = math.cos(orbit["i"]), math.sin(orbit["i"])
    cr, sr = math.cos(orbit["raan"]), math.sin(orbit["raan"])
    cw, sw = math.cos(orbit["argp"]), math.sin(orbit["argp"])
    P = (cr * cw - sr * sw * ci, sr * cw + cr * sw * ci, sw * si)
    Q = (-cr * sw - sr * cw * ci, -sr * sw + cr * cw * ci, cw * si)
    pos = tuple(r_pf[0] * P[k_] + r_pf[1] * Q[k_] for k_ in range(3))
    vel = tuple(v_pf[0] * P[k_] + v_pf[1] * Q[k_] for k_ in range(3))
    return pos, vel


def eci_to_ecef(v, t):
    theta = math.fmod(GMST_J2000_DEG + GMST_DEG_PER_DAY * t / 86400.0, 360.0) * DEG
    c, s = math.cos(theta), math.sin(theta)
    return (c * v[0] + s * v[1], -s * v[0] + c * v[1], v[2])


def station_ecef(lat, lon, alt):
    N = WGS84_A / math.sqrt(1.0 - WGS84_E2 * math.sin(lat) ** 2)
    return ((N + alt) * math.cos(lat) * math.cos(lon),
            (N + alt) * math.cos(lat) * math.sin(lon),
            (N * (1.0 - WGS84_E2) + alt) * math.sin(lat))


def elevation(sat_ecef, lat, lon, alt):
    """Elevation angle (radians) of an ECEF point seen from a station."""
    st = station_ecef(lat, lon, alt)
    up = (math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat))
    d = [sat_ecef[k] - st[k] for k in range(3)]
    dist = math.sqrt(sum(x * x for x in d))
    return math.asin(sum(d[k] * up[k] for k in range(3)) / dist)


# Test cases: (name, Vyoma source, expected printed values)
ORBIT = "Keplerian(a: 7000.0km, e: 0.05, i: 51.6deg, raan: 40.0deg, argp: 30.0deg, nu: 10.0deg)"
ORB = keplerian(7.0e6, 0.05, 51.6 * DEG, 40.0 * DEG, 30.0 * DEG, 10.0 * DEG)
EPOCH = "2000-01-01T12:20:00Z"
T = epoch_seconds(EPOCH)
STATION = (0.0, 30.0 * DEG, 0.0)
HEADER = (f"Orbit orbit = {ORBIT};\n"
          "Satellite sat = Satellite { orbit: orbit };\n"
          f'Epoch t = Epoch("{EPOCH}");\n')


def cases():
    pos_eci, _ = state(ORB, T)
    pos0, vel0 = state(ORB, ORB["t0"])
    ecef = eci_to_ecef(pos_eci, T)
    return [
        ("eci_position", HEADER +
         "SpatialVector<Frame::ECI> p = sat.position(t);\n"
         "print(p.x);\nprint(p.y);\nprint(p.z);\n", list(pos_eci)),
        ("orbit_pos_vel", HEADER +
         "SpatialVector<Frame::ECI> p = sat.orbit.pos;\n"
         "SpatialVector<Frame::ECI> v = sat.orbit.vel;\n"
         "print(p.x);\nprint(p.y);\nprint(p.z);\n"
         "print(v.x);\nprint(v.y);\nprint(v.z);\n", list(pos0) + list(vel0)),
        ("ecef_position", HEADER +
         "SpatialVector<Frame::ECEF> p = sat.position(t).in_frame(Frame::ECEF, t);\n"
         "print(p.x);\nprint(p.y);\nprint(p.z);\n", list(ecef)),
        ("elevation", HEADER +
         "GroundStation gs = GroundStation { latitude: 0.0deg, longitude: 30.0deg, "
         "altitude: 0.0m, min_elevation: 10.0deg };\n"
         "SpatialVector<Frame::ECEF> p = sat.position(t).in_frame(Frame::ECEF, t);\n"
         "print(p.elevation(gs, t));\n", [elevation(ecef, *STATION)]),
    ]


def close(got, want):
    return abs(got - want) <= max(1e-6 * abs(want), 1e-3)


def run_case(vyoma, name, source, expected, workdir):
    vy = os.path.join(workdir, name + ".vy")
    exe = os.path.join(workdir, name)
    with open(vy, "w") as f:
        f.write(source)
    build = subprocess.run([vyoma, "-o", exe, vy], capture_output=True, text=True)
    if build.returncode != 0:
        return False, "compile failed: " + build.stderr.strip().splitlines()[-1]
    run = subprocess.run([exe], capture_output=True, text=True, timeout=20)
    got = [float(x) for x in run.stdout.split()]
    if len(got) != len(expected):
        return False, f"expected {len(expected)} values, got {len(got)}"
    bad = [(g, w) for g, w in zip(got, expected) if not close(g, w)]
    if bad:
        return False, "mismatch " + ", ".join(f"{g:.6f} vs {w:.6f}" for g, w in bad)
    return True, ""


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vyoma", help="path to the vyoma compiler; omit to print reference values")
    args = parser.parse_args()
    if not args.vyoma:
        for name, _, expected in cases():
            print(name, " ".join(f"{x:.6f}" for x in expected))
        return 0
    failed = 0
    with tempfile.TemporaryDirectory() as workdir:
        for name, source, expected in cases():
            ok, why = run_case(args.vyoma, name, source, expected, workdir)
            print(("PASS " if ok else "FAIL ") + name + ("" if ok else ": " + why))
            failed += not ok
    total = len(cases())
    print(f"reference checks: {total - failed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
