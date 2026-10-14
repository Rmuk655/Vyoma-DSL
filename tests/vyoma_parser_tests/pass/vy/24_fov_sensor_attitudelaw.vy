// Whitepaper 2.6/2.8: FOV, Sensor and AttitudeLaw scoped constructors and member reads.
FOV fov_circ = FOV::Circular(half_angle: 15.0deg);
FOV fov_rect = FOV::Rectangular(azimuth: 45.0deg, elevation: 1.5deg);
Angle cone_angle = fov_circ.half_angle;
Sensor optical = Sensor { fov: FOV::Circular(half_angle: 15.0deg) };
Sensor radar = Sensor { fov: fov_rect, range_limit: 2000.0km };
Sensor none = Sensor::None;
AttitudeLaw law1 = AttitudeLaw::NadirPointing;
AttitudeLaw law2 = AttitudeLaw::TargetTracking(target: gs_1);
