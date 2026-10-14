// Whitepaper 2.8: SpatialVector operators and methods, including a chained call.
SpatialVector<Frame::ECI> v_sum = v1_eci + v2_eci;
SpatialVector<Frame::ECI> v_scaled = v1_eci * 2.5;
Double proj = r1.dot(r2);
SpatialVector<Frame::ECI> h = r1.cross(r2);
SpatialVector<Frame::ECI> r1_hat = r1.unit();
Double mag = r1.magnitude();
Double projection = r_sat.unit().dot(r_sun.unit());
Array<Array<Double>> chained = dcm1.mult(dcm2);
