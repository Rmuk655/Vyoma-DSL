Orbit o1 = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Orbit o2 = Keplerian(a: 7200.0km, e: 0.002, i: 51.6deg, raan: 40.0deg, argp: 0.0deg, nu: 10.0deg);
Satellite s1 = Satellite { orbit: o1 };
Satellite s2 = Satellite { orbit: o2 };
GroundStation g1 = GroundStation { latitude: 13.72deg, longitude: 80.23deg, altitude: 1.0m, min_elevation: 10.0deg };
GroundStation g2 = GroundStation { latitude: 28.6deg, longitude: 77.2deg, altitude: 200.0m, min_elevation: 5.0deg };
Constellation fleet = [s1, s2];
GroundNetwork network = [g1, g2];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-02T00:00:00Z") step 60s;
sweep (s in fleet, g in network) over (t in window) {
    SpatialVector<Frame::ECEF> p = s.position(t).in_frame(Frame::ECEF, t);
    Angle el = p.elevation(g, t);
    when (el >= g.min_elevation) { print(el); }
}
