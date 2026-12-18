// Constant station latitude and elevation mask must lie within -90deg and 90deg.
// Longitude wraps (-280deg and 200deg are valid), but a value past a full turn is rejected.
GroundStation g = GroundStation { latitude: 120.0deg, longitude: 400.0deg, altitude: 1.0m, min_elevation: -95.0deg };
GroundStation h = GroundStation { latitude: 10.0deg, longitude: -280.0deg };
GroundStation k = GroundStation { latitude: 10.0deg, longitude: 200.0deg };
