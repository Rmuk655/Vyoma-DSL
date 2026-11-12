GroundStation gs1 = GroundStation { latitude: 37.77deg, longitude: -122.41deg };
GroundStation gs2 = GroundStation { latitude: 52.52deg, longitude: 13.40deg };
Target t1 = Target { latitude: 34.05deg, longitude: -118.24deg };
GroundNetwork net1 = [gs1, gs2, t1];
GroundNetwork net2 = [t1, gs1];
Int n = net1.size;
Angle lat = net2[0].latitude;
