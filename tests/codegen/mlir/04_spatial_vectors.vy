SpatialVector<Frame::ECI> first = SpatialVector<Frame::ECI>(x: 1.0, y: 0.0, z: 0.0);
SpatialVector<Frame::ECI> second = SpatialVector<Frame::ECI>(x: 0.0, y: 1.0, z: 0.0);
SpatialVector<Frame::ECI> sum = first + second;
Double magnitude = sum.magnitude();
