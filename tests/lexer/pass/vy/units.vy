// units.vy -- unit-suffix rule (plan 3)

// every unit
500.0km 45.0m
98.2deg 1.57rad
5s 2.0hours 3min 2.0days

// integers with a unit are allowed
5s
10m
3km
90deg
2days

// 5min must be 5 + min, never 5m + in
5min
5.0min

// exponent form followed by unit
1.5e3km
2.5E-2rad

// minus is never folded into the literal
-122.41deg
-5s
x-5
x-5s
x - 5s

// bare unit names are identifiers
s
min
m
km

// space between number and unit: DOUBLE_LIT then IDENT
500.0 km
5 s

// units inside expressions
Duration d = 5s + 2min;
Distance r = 2500.0m;
Angle a = -10.0deg;
