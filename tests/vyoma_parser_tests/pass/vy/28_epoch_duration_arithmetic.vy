// Whitepaper 2.4: Epoch and Duration arithmetic and mixed-unit Distance/Angle sums.
Epoch start_time = Epoch("2026-04-01T00:00:00Z");
Duration horizon = 2.0days;
Epoch end_time = start_time + horizon;
Duration elapsed = end_time - start_time;
Epoch target_time = start_time + 120.0s;
Distance d_total = 1500.0m + 2.5km;
Angle a_total = 45.0deg + 0.5rad;
