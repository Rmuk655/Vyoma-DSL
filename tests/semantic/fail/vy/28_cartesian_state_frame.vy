SpatialVector<Frame::ECEF> pos = SpatialVector<Frame::ECEF>(x: 1.0, y: 2.0, z: 3.0);
SpatialVector<Frame::ECEF> vel = SpatialVector<Frame::ECEF>(x: 0.0, y: 1.0, z: 0.0);
Orbit o = CartesianState(pos: pos, vel: vel);
