Sensor cam = Sensor {
    fov: FOV::Circular(half_angle: 15.0deg)
};
Sensor tilted = Sensor {
    fov: FOV::Circular(half_angle: 10.0deg),
    boresight: SpatialVector<Frame::Body>(x: 0.0, y: 1.0, z: 0.0),
    range_limit: 2000.0km
};
Distance r = cam.range_limit;
FOV f = tilted.fov;
SpatialVector<Frame::Body> b = cam.boresight;
Angle h = f.half_angle;
