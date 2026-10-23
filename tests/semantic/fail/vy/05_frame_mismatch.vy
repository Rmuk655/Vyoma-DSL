SpatialVector<Frame::ECI> first = SpatialVector<Frame::ECI>(x: 1.0, y: 0.0, z: 0.0);
SpatialVector<Frame::ECEF> second = SpatialVector<Frame::ECEF>(x: 0.0, y: 1.0, z: 0.0);
SpatialVector<Frame::ECI> invalid = first + second;
