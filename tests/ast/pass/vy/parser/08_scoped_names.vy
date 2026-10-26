// Required: scoped names in expressions and constructor/call positions.
Frame selected = Frame::ECI;
FOV cone = FOV::Circular(half_angle: 15.0deg);
AttitudeLaw law = AttitudeLaw::TargetTracking(target);
Sensor none = Sensor::None;
