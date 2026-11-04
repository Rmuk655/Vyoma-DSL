Orbit orbit = Keplerian(a: 7000.0km, e: 0.001, i: 0.0deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite satellite = Satellite { orbit: orbit };
Satellite first = satellite;
Satellite second = satellite;
Constellation fleet = [first, second];
Int size = fleet.size;
Satellite selected = fleet[0];
