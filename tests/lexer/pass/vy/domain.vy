// domain.vy -- domain constructs (plan 6)

// enums and constructors
Frame::ECI Frame::ECEF Frame::ENU
AttitudeLaw::NadirPointing AttitudeLaw::SunPointing AttitudeLaw::TargetTracking
Sensor::None
FOV::Circular(half_angle: 15.0deg)
FOV::Rectangular(az: 10.0deg, el: 5.0deg)

// Epoch and TimeGrid
Epoch("2026-04-01T00:00:00Z")
Epoch start_time = Epoch("2026-04-01T00:00:00Z");
Epoch end_time = start_time + horizon;
Duration elapsed = end_time - start_time;
TimeGrid analysis_window = start_time to end_time step step_size;

// member access on collection elements
fleet2[0].mass
fleet2[0].mass = 150.0;
net1[0].min_elevation = 12.0deg;
Int total_sats = fleet2.size;

// generic spatial vector
SpatialVector<Frame::ECI> pos_eci = SpatialVector<Frame::ECI>(
    x: 7000000.0, y: 0.0, z: 0.0
);
SpatialVector<Frame::ECEF> pos_ecef = pos_eci.in_frame(Frame::ECEF, current_time);

// satellite block initialization
Satellite sentinel = Satellite {
    label: "Sentinel-1A",
    orbit: leo_orbit,
    mass: 250.0,
    drag_coefficient: 2.2,
    primary_sensor: optical_cam,
    attitude: AttitudeLaw::NadirPointing
};

// sweep / when
sweep (sat in fleet1, gs in net1, t in analysis_window) when (elevation(sat, gs, t) >= gs.min_elevation) {
    count += 1;
}
