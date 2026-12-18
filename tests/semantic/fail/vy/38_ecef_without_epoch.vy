// ECI to ECEF depends on the Earth rotation angle, so it needs an Epoch.
SpatialVector<Frame::ECI> v = SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0);
SpatialVector<Frame::ECEF> w = v.in_frame(Frame::ECEF);
