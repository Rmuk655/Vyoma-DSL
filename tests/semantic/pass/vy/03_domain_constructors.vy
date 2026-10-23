Orbit orbit = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orbit, mass: 250.0 };
GroundStation station = GroundStation { latitude: 52.52deg, longitude: 13.40deg };
