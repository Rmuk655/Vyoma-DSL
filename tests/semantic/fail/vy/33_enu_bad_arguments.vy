Epoch t0 = Epoch("2026-04-01T00:00:00Z");
GroundStation gs = GroundStation { latitude: 40.01deg, longitude: -105.27deg };
SpatialVector<Frame::ECI> r_eci = SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0);
SpatialVector<Frame::ENU> a = r_eci.in_frame(Frame::ENU, gs);
SpatialVector<Frame::ENU> b = r_eci.in_frame(Frame::ECEF, t0).in_frame(Frame::ENU, t0);
