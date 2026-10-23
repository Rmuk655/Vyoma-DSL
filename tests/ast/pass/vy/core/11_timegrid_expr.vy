// AST test: TimeGrid range expression (start to end step dur).
TimeGrid grid = start_epoch to end_epoch step 60s;
TimeGrid grid2 = Epoch("2026-01-01T00:00:00Z") to Epoch("2026-01-02T00:00:00Z") step 5min;

