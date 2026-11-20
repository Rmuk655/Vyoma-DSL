// Whitepaper section 3.2, using deterministic embedded assets instead of external files.
Target target = Target { latitude: 13.72deg, longitude: 80.23deg };
GroundStation station = GroundStation { latitude: 28.6deg, longitude: 77.2deg };
Sensor camera = Sensor { fov: FOV::Circular(half_angle: 15.0deg), boresight: SpatialVector<Frame::Body>(x: 0.0, y: 0.0, z: 1.0), range_limit: 2000.0km };
Orbit orb = Keplerian(a: 7000.0km, e: 0.001, i: 98.2deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Orbit orb2 = Keplerian(a: 7200.0km, e: 0.002, i: 51.6deg, raan: 40.0deg, argp: 0.0deg, nu: 10.0deg);
Satellite sat = Satellite { orbit: orb, primary_sensor: camera, attitude: AttitudeLaw::TargetTracking(target: target) };
Satellite sat2 = Satellite { orbit: orb2, primary_sensor: camera };
Constellation fleet = [sat, sat2];
GroundNetwork targets = [target, station];
TimeGrid window = Epoch("2026-10-01T00:00:00Z") to Epoch("2026-10-02T00:00:00Z") step 30s;
sweep (s in fleet, tgt in targets) over (t in window) {
    SpatialVector<Frame::ECEF> sat_pos = s.position(t).in_frame(Frame::ECEF, t);
    SpatialVector<Frame::ECEF> target_pos = tgt.position();
    Distance range = sat_pos.distance(target_pos);
    when (range <= s.primary_sensor.range_limit) {
        Angle el = sat_pos.elevation(tgt, t);
        when (el >= 20.0deg) {
            print(t);
            print(range);
        }
    }
}
