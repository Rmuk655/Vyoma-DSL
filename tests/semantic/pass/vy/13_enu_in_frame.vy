Epoch start_time = Epoch("2026-04-01T00:00:00Z");
GroundStation gs = GroundStation { latitude: 40.01deg, longitude: -105.27deg };
Target obs = Target { latitude: 34.05deg, longitude: -118.24deg };
AttitudeLaw tracking_law = AttitudeLaw::TargetTracking(gs);
SpatialVector<Frame::ECI> r_eci = SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0);
SpatialVector<Frame::ECEF> r_ecef = r_eci.in_frame(Frame::ECEF, start_time);
SpatialVector<Frame::ENU> r_enu = r_ecef.in_frame(Frame::ENU, gs);
SpatialVector<Frame::ENU> r_obs = r_ecef.in_frame(Frame::ENU, obs);
