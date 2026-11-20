// Whitepaper section 3.1, with its position placeholders filled in.
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat1 = Satellite { orbit: orb };
GroundStation shar = GroundStation { latitude: 13.72deg, longitude: 80.23deg, altitude: 1.0m, min_elevation: 10.0deg };
Constellation fleet = [sat1];
GroundNetwork network = [shar];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-02T00:00:00Z") step 60s;
sweep (s in fleet, g in network) over (t in window) {
    SpatialVector<Frame::ECEF> sat_pos = s.position(t).in_frame(Frame::ECEF, t);
    SpatialVector<Frame::ECEF> station_pos = g.position();
    Angle el = sat_pos.elevation(g, t);
    when (el >= g.min_elevation) {
        Distance slant_range = sat_pos.distance(station_pos);
        print(t);
        print(slant_range);
    }
}
