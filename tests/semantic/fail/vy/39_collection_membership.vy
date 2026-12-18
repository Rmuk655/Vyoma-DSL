// Members of a Constellation cannot be replaced.
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat1 = Satellite { orbit: orb };
Satellite sat2 = Satellite { orbit: orb };
Constellation fleet = [sat1];
fleet[0] = sat2;
