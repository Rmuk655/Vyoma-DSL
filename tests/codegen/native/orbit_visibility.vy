Orbit orbit = Keplerian(a: 7000.0km, e: 0.0, i: 0.0deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite satellite = Satellite { orbit: orbit };
GroundStation station = GroundStation { latitude: 0.0deg, longitude: -280.46061837deg, altitude: 0.0m, min_elevation: 10.0deg };
Epoch instant = Epoch("2000-01-01T12:00:00Z");
SpatialVector<Frame::ECEF> position = satellite.position(instant).in_frame(Frame::ECEF, instant);
Boolean visible = position.has_line_of_sight(station, instant);
print(visible);
