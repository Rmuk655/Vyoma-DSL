// Whitepaper 2.8: the three in_frame call shapes (epoch, asset, attitude law plus epoch).
SpatialVector<Frame::ECEF> r_ecef = r_eci.in_frame(Frame::ECEF, start_time);
SpatialVector<Frame::ENU> r_enu = r_ecef.in_frame(Frame::ENU, gs);
SpatialVector<Frame::Body> r_body = r_eci.in_frame(Frame::Body, tracking_law, start_time);
