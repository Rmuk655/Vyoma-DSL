GroundStation gs1 = GroundStation { latitude: 37.77deg, longitude: -122.41deg };
Target t1 = Target { latitude: 34.05deg, longitude: -118.24deg };
GroundNetwork net = [t1, gs1];
Orbit orbit = Keplerian(a: 7000.0km, e: 0.001, i: 0.0deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite satellite = Satellite { orbit: orbit };
Constellation fleet = [satellite];
TimeGrid window = Epoch("2026-01-01T00:00:00Z") to Epoch("2026-01-01T02:00:00Z") step 1.0hours;
sweep (sat in fleet, g in net) over (epoch in window) {
    when (g.latitude > 0.0deg) {
        print(g.latitude);
    }
}
print(net[1].min_elevation);
