// Whitepaper 2.6: Constellation and GroundNetwork literals, loaders, WalkerDelta, size, indexed writes.
Constellation fleet1 = [sat1, sat2];
Constellation fleet2 = LoadTLE("active_fleet.tle");
Constellation fleet3 = WalkerDelta(sats: 24, planes: 6, inc: 53.0deg, alt: 550.0km);
GroundNetwork net1 = [gs1, gs2, tgt1];
GroundNetwork net2 = LoadGroundStations("stations.json");
Int total_sats = fleet2.size;
Satellite first = fleet2[0];
fleet2[0].mass = 150.0;
net1[0].min_elevation = 12.0deg;
