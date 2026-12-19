#!/usr/bin/env python3
"""Independent numeric reference for Vyoma programs.

Pure Python (no compiler code): two-body Kepler propagation, ECI to ECEF
rotation (IAU-76/FK5 precession, nutation, GMST), WGS84 station position and elevation. With --vyoma it
compiles small Vyoma programs, runs them and compares the printed numbers
with this reference.

  python3 tests/reference/vyoma_ref.py                         # print reference values
  python3 tests/reference/vyoma_ref.py --vyoma build-backend/vyoma
"""
import argparse
import datetime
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
    """Seconds since J2000 (2000-01-01T12:00:00Z), Gregorian calendar."""
    date, time = iso.rstrip("Z").split("T")
    year, month, day = (int(x) for x in date.split("-"))
    hour, minute, sec = time.split(":")
    days = (datetime.date(year, month, day) - datetime.date(2000, 1, 1)).days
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


# IAU-1980 nutation series (106 terms): multipliers of l, l', F, D, Omega;
# dpsi = (A + B*T) sin(arg), deps = (C + D*T) cos(arg), in 0.0001 arcsec.
NUT80 = (
    (0, 0, 0, 0, 1, -171996, -174.2, 92025, 8.9),
    (0, 0, 2, -2, 2, -13187, -1.6, 5736, -3.1),
    (0, 0, 2, 0, 2, -2274, -0.2, 977, -0.5),
    (0, 0, 0, 0, 2, 2062, 0.2, -895, 0.5),
    (0, 1, 0, 0, 0, 1426, -3.4, 54, -0.1),
    (1, 0, 0, 0, 0, 712, 0.1, -7, 0),
    (0, 1, 2, -2, 2, -517, 1.2, 224, -0.6),
    (0, 0, 2, 0, 1, -386, -0.4, 200, 0),
    (1, 0, 2, 0, 2, -301, 0, 129, -0.1),
    (0, -1, 2, -2, 2, 217, -0.5, -95, 0.3),
    (1, 0, 0, -2, 0, -158, 0, -1, 0),
    (0, 0, 2, -2, 1, 129, 0.1, -70, 0),
    (-1, 0, 2, 0, 2, 123, 0, -53, 0),
    (1, 0, 0, 0, 1, 63, 0.1, -33, 0),
    (0, 0, 0, 2, 0, 63, 0, -2, 0),
    (-1, 0, 2, 2, 2, -59, 0, 26, 0),
    (-1, 0, 0, 0, 1, -58, -0.1, 32, 0),
    (1, 0, 2, 0, 1, -51, 0, 27, 0),
    (2, 0, 0, -2, 0, 48, 0, 1, 0),
    (-2, 0, 2, 0, 1, 46, 0, -24, 0),
    (0, 0, 2, 2, 2, -38, 0, 16, 0),
    (2, 0, 2, 0, 2, -31, 0, 13, 0),
    (2, 0, 0, 0, 0, 29, 0, -1, 0),
    (1, 0, 2, -2, 2, 29, 0, -12, 0),
    (0, 0, 2, 0, 0, 26, 0, -1, 0),
    (0, 0, 2, -2, 0, -22, 0, 0, 0),
    (-1, 0, 2, 0, 1, 21, 0, -10, 0),
    (0, 2, 0, 0, 0, 17, -0.1, 0, 0),
    (0, 2, 2, -2, 2, -16, 0.1, 7, 0),
    (-1, 0, 0, 2, 1, 16, 0, -8, 0),
    (0, 1, 0, 0, 1, -15, 0, 9, 0),
    (1, 0, 0, -2, 1, -13, 0, 7, 0),
    (0, -1, 0, 0, 1, -12, 0, 6, 0),
    (2, 0, -2, 0, 0, 11, 0, 0, 0),
    (-1, 0, 2, 2, 1, -10, 0, 5, 0),
    (1, 0, 2, 2, 2, -8, 0, 3, 0),
    (0, -1, 2, 0, 2, -7, 0, 3, 0),
    (0, 0, 2, 2, 1, -7, 0, 3, 0),
    (1, 1, 0, -2, 0, -7, 0, 0, 0),
    (0, 1, 2, 0, 2, 7, 0, -3, 0),
    (-2, 0, 0, 2, 1, -6, 0, 3, 0),
    (0, 0, 0, 2, 1, -6, 0, 3, 0),
    (2, 0, 2, -2, 2, 6, 0, -3, 0),
    (1, 0, 0, 2, 0, 6, 0, 0, 0),
    (1, 0, 2, -2, 1, 6, 0, -3, 0),
    (0, 0, 0, -2, 1, -5, 0, 3, 0),
    (0, -1, 2, -2, 1, -5, 0, 3, 0),
    (2, 0, 2, 0, 1, -5, 0, 3, 0),
    (1, -1, 0, 0, 0, 5, 0, 0, 0),
    (1, 0, 0, -1, 0, -4, 0, 0, 0),
    (0, 0, 0, 1, 0, -4, 0, 0, 0),
    (0, 1, 0, -2, 0, -4, 0, 0, 0),
    (1, 0, -2, 0, 0, 4, 0, 0, 0),
    (2, 0, 0, -2, 1, 4, 0, -2, 0),
    (0, 1, 2, -2, 1, 4, 0, -2, 0),
    (1, 1, 0, 0, 0, -3, 0, 0, 0),
    (1, -1, 0, -1, 0, -3, 0, 0, 0),
    (-1, -1, 2, 2, 2, -3, 0, 1, 0),
    (0, -1, 2, 2, 2, -3, 0, 1, 0),
    (1, -1, 2, 0, 2, -3, 0, 1, 0),
    (3, 0, 2, 0, 2, -3, 0, 1, 0),
    (-2, 0, 2, 0, 2, -3, 0, 1, 0),
    (1, 0, 2, 0, 0, 3, 0, 0, 0),
    (-1, 0, 2, 4, 2, -2, 0, 1, 0),
    (1, 0, 0, 0, 2, -2, 0, 1, 0),
    (-1, 0, 2, -2, 1, -2, 0, 1, 0),
    (0, -2, 2, -2, 1, -2, 0, 1, 0),
    (-2, 0, 0, 0, 1, -2, 0, 1, 0),
    (2, 0, 0, 0, 1, 2, 0, -1, 0),
    (3, 0, 0, 0, 0, 2, 0, 0, 0),
    (1, 1, 2, 0, 2, 2, 0, -1, 0),
    (0, 0, 2, 1, 2, 2, 0, -1, 0),
    (1, 0, 0, 2, 1, -1, 0, 0, 0),
    (1, 0, 2, 2, 1, -1, 0, 1, 0),
    (1, 1, 0, -2, 1, -1, 0, 0, 0),
    (0, 1, 0, 2, 0, -1, 0, 0, 0),
    (0, 1, 2, -2, 0, -1, 0, 0, 0),
    (0, 1, -2, 2, 0, -1, 0, 0, 0),
    (1, 0, -2, 2, 0, -1, 0, 0, 0),
    (1, 0, -2, -2, 0, -1, 0, 0, 0),
    (1, 0, 2, -2, 0, -1, 0, 0, 0),
    (1, 0, 0, -4, 0, -1, 0, 0, 0),
    (2, 0, 0, -4, 0, -1, 0, 0, 0),
    (0, 0, 2, 4, 2, -1, 0, 0, 0),
    (0, 0, 2, -1, 2, -1, 0, 0, 0),
    (-2, 0, 2, 4, 2, -1, 0, 1, 0),
    (2, 0, 2, 2, 2, -1, 0, 0, 0),
    (0, -1, 2, 0, 1, -1, 0, 0, 0),
    (0, 0, -2, 0, 1, -1, 0, 0, 0),
    (0, 0, 4, -2, 2, 1, 0, 0, 0),
    (0, 1, 0, 0, 2, 1, 0, 0, 0),
    (1, 1, 2, -2, 2, 1, 0, -1, 0),
    (3, 0, 2, -2, 2, 1, 0, 0, 0),
    (-2, 0, 2, 2, 2, 1, 0, -1, 0),
    (-1, 0, 0, 0, 2, 1, 0, -1, 0),
    (0, 0, -2, 2, 1, 1, 0, 0, 0),
    (0, 1, 2, 0, 1, 1, 0, 0, 0),
    (-1, 0, 4, 0, 2, 1, 0, 0, 0),
    (2, 1, 0, -2, 0, 1, 0, 0, 0),
    (2, 0, 0, 2, 0, 1, 0, 0, 0),
    (2, 0, 2, -2, 1, 1, 0, -1, 0),
    (2, 0, -2, 0, 1, 1, 0, 0, 0),
    (1, -1, 0, -2, 0, 1, 0, 0, 0),
    (-1, 0, 0, 1, 1, 1, 0, 0, 0),
    (-1, -1, 0, 2, 1, 1, 0, 0, 0),
    (0, 1, 0, 1, 0, 1, 0, 0, 0),
)
ARCSEC = DEG / 3600.0


def rot(axis, angle):
    """Frame rotation R1/R2/R3 (axis 0/1/2) as a 3x3 list."""
    c, s = math.cos(angle), math.sin(angle)
    r = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
    i, j = (axis + 1) % 3, (axis + 2) % 3
    r[i][i], r[i][j], r[j][i], r[j][j] = c, s, -s, c
    return r


def matmul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def frame_matrix(t):
    """ECI (J2000) to ECEF: R3(GAST) N P, IAU-1976 precession, IAU-1980
    nutation, IAU-1982 GMST plus the equation of the equinoxes; t used as
    UT1 and TT, no polar motion."""
    days = t / 86400.0
    T = days / 36525.0
    turn = 1296000.0
    def arg(c0, c1, c2, c3, rev):
        return (math.fmod(c0 + (c1 + (c2 + c3 * T) * T) * T, turn) + math.fmod(rev * T, 1.0) * turn) * ARCSEC
    l = arg(485866.733, 715922.633, 31.310, 0.064, 1325.0)
    lp = arg(1287099.804, 1292581.224, -0.577, -0.012, 99.0)
    F = arg(335778.877, 295263.137, -13.257, 0.011, 1342.0)
    D = arg(1072261.307, 1105601.328, -6.891, 0.019, 1236.0)
    om = arg(450160.280, -482890.539, 7.455, 0.008, -5.0)
    dpsi = deps = 0.0
    for n in reversed(NUT80):
        a = n[0] * l + n[1] * lp + n[2] * F + n[3] * D + n[4] * om
        dpsi += (n[5] + n[6] * T) * math.sin(a)
        deps += (n[7] + n[8] * T) * math.cos(a)
    dpsi *= 1e-4 * ARCSEC
    deps *= 1e-4 * ARCSEC
    eps = (84381.448 + (-46.8150 + (-0.00059 + 0.001813 * T) * T) * T) * ARCSEC
    zeta = (2306.2181 + (0.30188 + 0.017998 * T) * T) * T * ARCSEC
    z = (2306.2181 + (1.09468 + 0.018203 * T) * T) * T * ARCSEC
    theta = (2004.3109 + (-0.42665 - 0.041833 * T) * T) * T * ARCSEC
    gmst = math.fmod(GMST_J2000_DEG + GMST_DEG_PER_DAY * days + (0.000387933 - T / 38710000.0) * T * T, 360.0)
    gast = gmst * DEG + dpsi * math.cos(eps) + (0.00264 * math.sin(om) + 0.000063 * math.sin(2.0 * om)) * ARCSEC
    m = rot(2, -zeta)
    for axis, angle in ((1, theta), (2, -z), (0, eps), (2, -dpsi), (0, -(eps + deps)), (2, gast)):
        m = matmul(rot(axis, angle), m)
    return m


def eci_to_ecef(v, t):
    m = frame_matrix(t)
    return tuple(sum(m[i][k] * v[k] for k in range(3)) for i in range(3))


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
EPOCH_2026 = "2026-10-01T06:00:00Z"   # 27 years of precession
T_2026 = epoch_seconds(EPOCH_2026)
STATION = (0.0, 30.0 * DEG, 0.0)
HEADER = (f"Orbit orbit = {ORBIT};\n"
          "Satellite sat = Satellite { orbit: orbit };\n"
          f'Epoch t = Epoch("{EPOCH}");\n')


def cases():
    pos_eci, _ = state(ORB, T)
    pos0, vel0 = state(ORB, ORB["t0"])
    ecef = eci_to_ecef(pos_eci, T)
    ecef_2026 = eci_to_ecef(state(ORB, T_2026)[0], T_2026)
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
        ("ecef_position_2026", HEADER.replace(EPOCH, EPOCH_2026) +
         "SpatialVector<Frame::ECEF> p = sat.position(t).in_frame(Frame::ECEF, t);\n"
         "print(p.x);\nprint(p.y);\nprint(p.z);\n", list(ecef_2026)),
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
