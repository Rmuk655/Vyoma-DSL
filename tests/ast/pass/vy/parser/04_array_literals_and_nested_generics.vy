// Required: array literals, Array<T> constructor calls, and nested generic types.
Array<Int> values = [1, 2, 3];
Array<Double> samples = Array<Double>(4, 0.0);
Array<Array<Double>> matrix = Array<Array<Double>>(3, Array<Double>(2, 0.0));
Array<Array<Int>> nested = [[1, 2], [3, 4]];
