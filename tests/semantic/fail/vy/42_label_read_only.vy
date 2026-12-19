GroundStation gs = GroundStation { label: "SHAR", latitude: 13.7deg, longitude: 80.2deg };
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orb, label: "Sat-A" };
gs.label = "Other";
sat.label = "Other";
