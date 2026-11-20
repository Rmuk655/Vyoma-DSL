// Whitepaper section 3.3, with a small reproducible fleet and a ten-second window.
Orbit orbit1 = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Orbit orbit2 = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.01deg);
Satellite active = Satellite { orbit: orbit1 };
Satellite debris = Satellite { orbit: orbit2 };
Constellation active_fleet = [active];
Constellation debris_catalog = [debris];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-01T00:00:10Z") step 1s;
Distance warning_threshold = 5.0km;
sweep (s1 in active_fleet, s2 in debris_catalog) over (t in window) {
    SpatialVector<Frame::ECI> s1_pos = s1.position(t);
    SpatialVector<Frame::ECI> s2_pos = s2.position(t);
    Distance separation = s1_pos.distance(s2_pos);
    when (separation <= warning_threshold) {
        print(t);
        print(separation);
    }
}
