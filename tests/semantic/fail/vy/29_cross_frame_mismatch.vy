SpatialVector<Frame::ECI> r = SpatialVector<Frame::ECI>(x: 1.0, y: 2.0, z: 3.0);
SpatialVector<Frame::ECEF> v = SpatialVector<Frame::ECEF>(x: 0.0, y: 1.0, z: 0.0);
SpatialVector<Frame::ECI> c = r.cross(v);
