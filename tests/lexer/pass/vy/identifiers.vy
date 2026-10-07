// identifiers.vy -- identifiers are never keywords (plan 2.3)
alt alt2 a_b_c x1 X A Z9 sat1 fleet2 net_1

// constructors and factories
Keplerian CartesianState TLE LoadTLE WalkerDelta LoadGroundStations

// enum members (after ::)
ECI ECEF ENU Body Circular Rectangular
NadirPointing SunPointing TargetTracking None

// field and method names
orbit latitude longitude min_elevation in_frame elevation dot label mass size

// bare unit names are identifiers when not attached to a number
m km deg rad s min hours days

// trailing underscore and digits are fine
x_ y_2_ long_identifier_with_many_parts_123
