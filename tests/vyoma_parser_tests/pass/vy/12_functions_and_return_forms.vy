// Required: function definitions, Void, parameters, and both return forms.
Int identity(Int input) {
    return input;
}
Void log_value(String message) {
    write(message);
    return;
}
Array<Double> make_values(Int size) {
    return Array<Double>(size, 0.0);
}
SpatialVector<Frame::ECEF> pass_vector(SpatialVector<Frame::ECEF> input) {
    return input;
}
