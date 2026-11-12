// Whitepaper section 3.5: verify reads observe the post-burn state.
SpatialVector<Frame::ECI> pos_initial = SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0);
SpatialVector<Frame::ECI> vel_initial = SpatialVector<Frame::ECI>(x: 0.0, y: 7500.0, z: 0.0);
Orbit parking = CartesianState(pos: pos_initial, vel: vel_initial);
Satellite sat = Satellite { orbit: parking, mass: 500.0 };
SpatialVector<Frame::ECI> delta_v = SpatialVector<Frame::ECI>(x: 0.0, y: 100.0, z: 0.0);
print(sat.orbit.vel.y);
SpatialVector<Frame::ECI> v_new = sat.orbit.vel + delta_v;
sat.orbit = CartesianState(pos: sat.orbit.pos, vel: v_new);
sat.mass = 495.0;
print(sat.orbit.vel.y);
print(sat.mass);
