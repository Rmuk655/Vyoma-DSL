Sensor cam = Sensor {
    fov: FOV::Circular(half_angle: 15.0deg)
};
Sensor tilted = Sensor {
    fov: FOV::Circular(half_angle: 10.0deg),
    boresight: SpatialVector<Frame::Body>(x: 0.0, y: 1.0, z: 0.0),
    range_limit: 2000.0km
};
Orbit o = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite s = Satellite { orbit: o, primary_sensor: tilted };
print(cam.range_limit);
print(tilted.range_limit);
print(tilted.fov.half_angle);
print(s.primary_sensor.range_limit);
print(cam.boresight.x);
print(cam.boresight.y);
print(cam.boresight.z);
print(tilted.boresight.y);
SpatialVector<Frame::ECI> p = SpatialVector<Frame::ECI>(x: 7000000.0, y: 1.0, z: 2.0);
print(p.x);
print(p.z);
