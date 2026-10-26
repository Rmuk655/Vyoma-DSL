Orbit orbit = Keplerian(a: 7000.0km, e: 0.001, i: 0.0deg, raan: 0.0deg, argp: 0.0deg, nu: 0.0deg);
Satellite sat = Satellite { orbit: orbit };
Constellation fleet = [sat];
TimeGrid window = Epoch("2026-01-01T00:00:00Z") to Epoch("2026-01-02T00:00:00Z") step 1.0hours;
Double threshold = 10.0;
sweep (item in fleet) over (epoch in window) {
    when (sat.position(epoch).magnitude() > threshold) {
        print(threshold);
    }
}
