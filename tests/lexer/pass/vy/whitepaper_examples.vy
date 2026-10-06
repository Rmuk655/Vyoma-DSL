// whitepaper_examples.vy -- whitepaper code blocks, normalized to final names
// (Vector3D->SpatialVector, kg removed, name/lat/lon/alt -> label/latitude/longitude/altitude)

// ===== 2.1.2 Arrays =====
// Literal initialization (size inferred as 3)
Array<Double> coefficients = [0.0012, 0.0456, 0.9821];
// Explicit size initialization (length = 100, fill value = 0.0)
Array<Double> telemetry = Array<Double>(100, 0.0);
// Element retrieval
Double first_coeff = coefficients[0];
// Element modification
telemetry[1] = 45.2;

// ===== 2.1.3 Measurements and temporal =====
Distance alt = 500.0km;
Distance range = 2500.0m;
Angle elevation_mask = 10.0deg;
Angle anomaly = 1.57rad;
Duration step_size = 5s;
Duration horizon = 2.0hours;

Epoch start_time = Epoch("2026-04-01T00:00:00Z");
Epoch end_time = start_time + horizon;
Duration elapsed = end_time - start_time;

TimeGrid analysis_window = start_time to end_time step step_size;

// ===== 2.1.4 Satellite =====
Satellite sat1 = Satellite {
    orbit: leo_orbit
};

Satellite sentinel = Satellite {
    label: "Sentinel-1A",
    orbit: leo_orbit,
    mass: 250.0,
    drag_coefficient: 2.2,
    primary_sensor: optical_cam,
    attitude: AttitudeLaw::NadirPointing
};

String display_name = sentinel.label;
Double m = sat1.mass;
sat1.mass = 150.0;
sat1.attitude = AttitudeLaw::SunPointing;

// ===== GroundStation =====
GroundStation gs1 = GroundStation {
    latitude: 37.77deg,
    longitude: -122.41deg
};

GroundStation gs2 = GroundStation {
    label: "SVT-Station",
    latitude: 52.52deg,
    longitude: 13.40deg,
    altitude: 45.0m,
    min_elevation: 15.0deg
};

Angle mask = gs1.min_elevation;
gs1.min_elevation = 12.5deg;

// ===== Target =====
Target tgt1 = Target {
    latitude: 34.05deg,
    longitude: -118.24deg
};

Angle lat = tgt1.latitude;
tgt1.altitude = 100.0m;

// ===== Constellation =====
Constellation fleet1 = [sat1, sat2];
Constellation fleet2 = LoadTLE("active_fleet.tle");
Constellation fleet3 = WalkerDelta(
    sats: 24, planes: 6, inc: 53.0deg, alt: 550.0km
);

Satellite sat = fleet2[0];
Int total_sats = fleet2.size;
fleet2[0].mass = 150.0;

// ===== GroundNetwork =====
GroundNetwork net1 = [gs1, gs2, tgt1];
GroundNetwork net2 = LoadGroundStations("stations.json");

GroundStation station = net1[0];
Int station_count = net1.size;
net1[0].min_elevation = 12.0deg;

// ===== 2.1.5 SpatialVector =====
SpatialVector<Frame::ECI> pos_eci = SpatialVector<Frame::ECI>(
    x: 7000000.0, y: 0.0, z: 0.0
);
SpatialVector<Frame::ECI> vel_eci = SpatialVector<Frame::ECI>(
    x: 0.0, y: 7500.0, z: 0.0
);
Double vx_val = vel_eci.x;

// ===== Orbit =====
Orbit orb1 = Keplerian(
    a: 7000.0km, e: 0.001, i: 98.2deg,
    raan: 0.0deg, argp: 0.0deg, nu: 0.0deg
);

Orbit orb2 = CartesianState(
    pos: SpatialVector<Frame::ECI>(x: 7000000.0, y: 0.0, z: 0.0),
    vel: SpatialVector<Frame::ECI>(x: 0.0, y: 7500.0, z: 0.0)
);

Orbit orb3 = TLE(
    line1: "1 25544U 98067A 24001.50000000 .00016717 00000+0 30000-3 0 9993",
    line2: "2 25544 51.6416 247.4627 0006703 130.5360 325.0288 15.49540000431658"
);

Distance semi_major_axis = orb1.a;
Angle inclination = orb1.i;

// ===== Sensor and frame conversion =====
Sensor cam = Sensor {
    fov: FOV::Circular(half_angle: 15.0deg)
};

Sensor optical_cam = Sensor {
    fov: FOV::Circular(half_angle: 15.0deg),
    boresight: SpatialVector<Frame::ECI>(x: 0.0, y: 0.0, z: 1.0)
};

Epoch current_time = Epoch("2026-04-01T00:00:00Z");
SpatialVector<Frame::ECEF> pos_ecef = pos_eci.in_frame(Frame::ECEF, current_time);
Double x_val = pos_ecef.x;

// ===== Network and fleet from files =====
Constellation fleet = LoadTLE("active_fleet.tle");
GroundNetwork network = LoadGroundStations("ground_network.json");

// ===== Illustrative sweep / when (whitepaper 2.1.10 gives no code; placeholder replaced) =====
sweep (sat in fleet1, gs in net1, t in analysis_window) when (elevation(sat, gs, t) >= gs.min_elevation) {
    count += 1;
}
