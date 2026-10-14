// Whitepaper 2.7: both Orbit constructors, named arguments, nested SpatialVector constructors.
Orbit orb1 = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Orbit orb2 = CartesianState(
    pos: SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0),
    vel: SpatialVector<Frame::ECI>(x: 0.0, y: 7500.0, z: 0.0)
);
Distance semi_major_axis = orb1.a;
Angle inclination = orb1.i;
