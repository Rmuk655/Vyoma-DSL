// AST test: type constructors vs struct initialisers.
Epoch ep = Epoch("2026-01-01T00:00:00Z");
SpatialVector<Frame::ECI> vec = SpatialVector<Frame::ECI>(x: 1.0, y: 2.0, z: 3.0);
Satellite sat = Satellite { mass: 100.0, name: "sat-1" };
Target tgt = Target { active: true };

