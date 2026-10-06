// arrays.vy -- Array<T> forms (plan 6)

// literal initialization
Array<Double> coefficients = [0.0012, 0.0456, 0.9821];
Array<Int> ids = [1, 2, 3];
Array<Double> empty_arr = [];

// explicit size initialization
Array<Double> telemetry = Array<Double>(100, 0.0);
Array<Int> counts = Array<Int>(10, 0);

// element access and modification
Double first_coeff = coefficients[0];
telemetry[1] = 45.2;
telemetry[i + 1] = telemetry[i] * 2.0;

// nested generics: no >> token, lexes as two >
Array<Array<Double>> grid = Array<Array<Double>>(3, Array<Double>(3, 0.0));
Array<Array<Array<Int>>> cube;

// arrays of units
Array<Distance> ranges = [500.0km, 45.0m, 1.5e3km];
Array<Duration> steps = [5s, 5min, 2.0hours];
