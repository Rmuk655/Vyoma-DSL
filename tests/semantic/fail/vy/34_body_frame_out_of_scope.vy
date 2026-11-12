Epoch start_time = Epoch("2026-04-01T00:00:00Z");
GroundStation gs = GroundStation { latitude: 40.01deg, longitude: -105.27deg };
AttitudeLaw tracking_law = AttitudeLaw::TargetTracking(gs);
SpatialVector<Frame::ECI> r_eci = SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0);
SpatialVector<Frame::Body> r_body = r_eci.in_frame(Frame::Body, tracking_law, start_time);
