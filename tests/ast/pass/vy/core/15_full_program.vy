// AST test: end-to-end realistic Vyoma script exercising all node types.
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg);
Satellite sat = Satellite { orbit: orb, mass: 250.0 };
GroundStation gs = GroundStation { latitude: 13.72deg, longitude: 80.23deg, min_elevation: 10.0deg };

Constellation fleet = [sat];
GroundNetwork net = [gs];
TimeGrid window = Epoch("2026-01-01T00:00:00Z") to Epoch("2026-01-02T00:00:00Z") step 60s;

sweep (s in fleet, g in net) over (t in window) {
    Angle el = s.elevation(g, t);
    when (el >= g.min_elevation) {
        Distance range = s.distance(g);
        Double snr = power / (range * range);
    }
}

