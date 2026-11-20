// Whitepaper section 3.4: the paper's simplified projection test, not a full shadow model.
SpatialVector<Frame::ECI> r_sun = SpatialVector<Frame::ECI>(x: 149597870700.0, y: 0.0, z: 0.0);
SpatialVector<Frame::ECI> r_sat = SpatialVector<Frame::ECI>(x: -7000000.0, y: 0.0, z: 0.0);
Double projection = r_sat.unit().dot(r_sun.unit());
Boolean in_eclipse = projection <= -0.2;
print(projection);
print(in_eclipse);
