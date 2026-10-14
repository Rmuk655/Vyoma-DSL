// Whitepaper 2.6: Satellite, GroundStation and Target block initialisers, member reads and writes.
Satellite sentinel = Satellite {
    label: "Sentinel-1A",
    orbit: leo_orbit,
    mass: 250.0,
    drag_coefficient: 2.2,
    primary_sensor: optical_cam,
    attitude: AttitudeLaw::NadirPointing
};
GroundStation gs2 = GroundStation {
    label: "SVT-Station",
    latitude: 52.52deg,
    longitude: 13.40deg,
    altitude: 45.0m,
    min_elevation: 15.0deg
};
Target tgt1 = Target { latitude: 34.05deg, longitude: -118.24deg };
String display_name = sentinel.label;
sentinel.mass = 150.0;
gs2.min_elevation = 12.5deg;
tgt1.altitude = 100.0m;
