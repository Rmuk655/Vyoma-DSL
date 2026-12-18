// The time axis may not reuse an outer name.
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat1 = Satellite { orbit: orb };
Constellation fleet = [sat1];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-01T00:02:00Z") step 60s;
Int t = 1;
sweep (s in fleet) over (t in window) {
    print(s.position(t).x);
}
