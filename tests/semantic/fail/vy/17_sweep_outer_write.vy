Int count = 0;
Constellation fleet = [];
TimeGrid window = Epoch("2026-01-01T00:00:00Z") to Epoch("2026-01-02T00:00:00Z") step 1.0hours;
sweep (sat in fleet) over (epoch in window) {
    count = 1;
}
