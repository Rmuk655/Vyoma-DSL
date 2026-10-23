// Required grammar shape: type followed by a non-empty named-field initialiser.
// Fields are syntactic only; semantic validity is outside parser scope.
Satellite satellite = Satellite { mass: 250.0, drag_coefficient: 2.2 };
Target target = Target { name: "target-a", active: true };
GroundStation station = GroundStation { name: "station-a", min_elevation: 10.0deg };
