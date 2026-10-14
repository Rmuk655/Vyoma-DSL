// Whitepaper 2.8: visibility, elevation and distance queries.
Boolean is_visible = r_ecef.has_line_of_sight(gs, current_time);
Angle el_angle = r_ecef.elevation(gs, current_time);
Distance inter_sat_range = sat1_pos.distance(sat2_pos);
