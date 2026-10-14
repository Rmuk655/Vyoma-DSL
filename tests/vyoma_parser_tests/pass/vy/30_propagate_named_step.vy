// Whitepaper 2.7: propagate with the keyword 'step' used as a named-argument name.
Array<Orbit> trajectory = init_orbit.propagate(
    start: t0,
    duration: 1.0days,
    step: 10.0s
);
SpatialVector<Frame::ECI> position = orb2.pos;
SpatialVector<Frame::ECI> velocity = orb2.vel;
