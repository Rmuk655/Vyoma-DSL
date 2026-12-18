// Forms that used to fail after --check: Int for Double fields, compound
// assignment on an element, frame comparison, String equality, distance to a station.
Orbit orb = Keplerian(a: 7000.0km, e: 0, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat1 = Satellite { orbit: orb, mass: 5 };
Array<Int> a = [1, 2];
Int i = 0;
a[0] += 1;
a[i + 1] *= 5;
SpatialVector<Frame::ECI> p = SpatialVector<Frame::ECI>(x: 1.0, y: 2.0, z: 3.0);
print(p.frame == Frame::ECI);
print("a" == "a");
GroundStation g = GroundStation { latitude: 0.0deg, longitude: 0.0deg, altitude: 0.0m, min_elevation: 10.0deg };
SpatialVector<Frame::ECEF> q = SpatialVector<Frame::ECEF>(x: 6379137.0, y: 0.0, z: 0.0);
print(q.distance(g));
Array<Double> masses = [1.0, 2.0, 3.0];
masses = [1.0, 2.0, 3.0, 4.0];
print(masses[3]);
