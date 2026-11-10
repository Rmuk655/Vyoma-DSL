#include "vyoma_rt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>

static const double VY_MU_EARTH = 3.986004418e14;

void vy_print_i64(int64_t v) {
    printf("%ld\n", (long)v);
}

void vy_print_f64(double v) {
    if (fabs(v) < 1e-12) {
        printf("0.0\n");
    } else {
        printf("%.6f\n", v);
    }
}

void vy_print_bool(int32_t v) {
    printf("%s\n", v ? "true" : "false");
}

void vy_print_str(const char* s, int64_t len) {
    if (!s) return;
    if (len >= 0) {
        fwrite(s, 1, (size_t)len, stdout);
        printf("\n");
    } else {
        printf("%s\n", s);
    }
}

void vy_print_newline(void) {
    printf("\n");
}

double vy_epoch_parse(const char* iso8601) {
    if (!iso8601) return 0.0;
    int year = 2000, month = 1, day = 1, hour = 12, min = 0;
    double sec = 0.0;
    sscanf(iso8601, "%d-%d-%dT%d:%d:%lf", &year, &month, &day, &hour, &min, &sec);

    // Approximate seconds since J2000 (2000-01-01T12:00:00Z)
    int64_t days = (year - 2000) * 365 + (year - 2000) / 4 + (month - 1) * 30 + (day - 1);
    double total_sec = (double)days * 86400.0 + ((double)hour - 12.0) * 3600.0 + (double)min * 60.0 + sec;
    return total_sec;
}

void vy_bounds_check_fail(int64_t index, int64_t size, int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: array index out of bounds: index %ld, size %ld at line %d, col %d\n",
            (long)index, (long)size, line, col);
    abort();
}

static void runtime_fail(const char* message) {
    fprintf(stderr, "Runtime error: %s\n", message);
    abort();
}

static int64_t checked_matrix_elements(int64_t rows, int64_t columns) {
    if (rows < 0 || columns < 0 ||
        (columns != 0 && rows > INT64_MAX / columns) ||
        (uint64_t)rows * (uint64_t)columns > SIZE_MAX / sizeof(double))
        runtime_fail("matrix dimensions are invalid or too large");
    return rows * columns;
}

int64_t vy_orbit_propagate_count(double start, double duration, double step,
                                 double semi_major_axis, double eccentricity) {
    if (!isfinite(start) || !isfinite(duration) || !isfinite(step) ||
        duration < 0.0 || step <= 0.0)
        runtime_fail("Orbit.propagate requires finite start, nonnegative duration and positive step");
    if (!isfinite(semi_major_axis) || semi_major_axis <= 0.0 ||
        !isfinite(eccentricity) || eccentricity < 0.0 || eccentricity >= 1.0)
        runtime_fail("Orbit.propagate requires a valid bound Keplerian orbit");
    double intervals = floor(duration / step);
    if (!isfinite(intervals) || intervals >= (double)INT64_MAX - 1.0)
        runtime_fail("Orbit.propagate result is too large");
    return (int64_t)intervals + 1;
}

void vy_matrix_dimension_fail(int64_t expected, int64_t actual) {
    fprintf(stderr, "Runtime error: matrix row width %ld does not match expected width %ld\n",
            (long)actual, (long)expected);
    abort();
}

void vy_matrix_transpose(const double* input, double* output,
                         int64_t rows, int64_t columns) {
    if (!input || !output) runtime_fail("matrix transpose received a null buffer");
    checked_matrix_elements(rows, columns);
    for (int64_t row = 0; row < rows; ++row)
        for (int64_t column = 0; column < columns; ++column)
            output[column * rows + row] = input[row * columns + column];
}

void vy_matrix_multiply(const double* lhs, const double* rhs, double* output,
                        int64_t lhs_rows, int64_t lhs_columns,
                        int64_t rhs_rows, int64_t rhs_columns) {
    if (!lhs || !rhs || !output) runtime_fail("matrix multiplication received a null buffer");
    checked_matrix_elements(lhs_rows, lhs_columns);
    checked_matrix_elements(rhs_rows, rhs_columns);
    checked_matrix_elements(lhs_rows, rhs_columns);
    if (lhs_columns != rhs_rows)
        runtime_fail("matrix multiplication dimensions do not match");
    for (int64_t row = 0; row < lhs_rows; ++row) {
        for (int64_t column = 0; column < rhs_columns; ++column) {
            double sum = 0.0;
            for (int64_t inner = 0; inner < lhs_columns; ++inner)
                sum += lhs[row * lhs_columns + inner] * rhs[inner * rhs_columns + column];
            output[row * rhs_columns + column] = sum;
        }
    }
}

void vy_matrix_vector_multiply(const double* matrix, const double* vector,
                               double* output, int64_t rows, int64_t columns) {
    if (!matrix || !vector || !output)
        runtime_fail("matrix-vector multiplication received a null buffer");
    if (rows != 3 || columns != 3)
        runtime_fail("SpatialVector matrix multiplication requires a 3x3 matrix");
    for (int64_t row = 0; row < 3; ++row) {
        output[row] = 0.0;
        for (int64_t column = 0; column < 3; ++column)
            output[row] += matrix[row * 3 + column] * vector[column];
    }
}

double vy_matrix_determinant(const double* matrix, int64_t rows, int64_t columns) {
    if (!matrix) runtime_fail("matrix determinant received a null buffer");
    int64_t count = checked_matrix_elements(rows, columns);
    if (rows != columns) runtime_fail("matrix determinant requires a square matrix");
    if (count == 0) return 1.0;
    double* work = (double*)malloc((size_t)count * sizeof(double));
    if (!work) runtime_fail("matrix determinant allocation failed");
    memcpy(work, matrix, (size_t)count * sizeof(double));
    double determinant = 1.0;
    int sign = 1;
    for (int64_t column = 0; column < rows; ++column) {
        int64_t pivot = column;
        for (int64_t row = column + 1; row < rows; ++row)
            if (fabs(work[row * rows + column]) > fabs(work[pivot * rows + column]))
                pivot = row;
        double pivot_value = work[pivot * rows + column];
        if (pivot_value == 0.0) {
            free(work);
            return 0.0;
        }
        if (pivot != column) {
            for (int64_t j = 0; j < rows; ++j) {
                double temp = work[column * rows + j];
                work[column * rows + j] = work[pivot * rows + j];
                work[pivot * rows + j] = temp;
            }
            sign = -sign;
        }
        pivot_value = work[column * rows + column];
        determinant *= pivot_value;
        for (int64_t row = column + 1; row < rows; ++row) {
            double factor = work[row * rows + column] / pivot_value;
            for (int64_t j = column + 1; j < rows; ++j)
                work[row * rows + j] -= factor * work[column * rows + j];
        }
    }
    free(work);
    return sign < 0 ? -determinant : determinant;
}

void vy_matrix_inverse(const double* matrix, double* output,
                       int64_t rows, int64_t columns) {
    if (!matrix || !output) runtime_fail("matrix inverse received a null buffer");
    int64_t count = checked_matrix_elements(rows, columns);
    if (rows != columns) runtime_fail("matrix inverse requires a square matrix");
    if (rows == 0) return;
    if (rows > INT64_MAX / 2) runtime_fail("matrix inverse dimensions are too large");
    int64_t width = rows * 2;
    int64_t augmented_count = checked_matrix_elements(rows, width);
    double* work = (double*)calloc((size_t)augmented_count, sizeof(double));
    if (!work) runtime_fail("matrix inverse allocation failed");
    for (int64_t row = 0; row < rows; ++row) {
        for (int64_t column = 0; column < rows; ++column)
            work[row * width + column] = matrix[row * rows + column];
        work[row * width + rows + row] = 1.0;
    }
    for (int64_t column = 0; column < rows; ++column) {
        int64_t pivot = column;
        for (int64_t row = column + 1; row < rows; ++row)
            if (fabs(work[row * width + column]) > fabs(work[pivot * width + column]))
                pivot = row;
        if (work[pivot * width + column] == 0.0) {
            free(work);
            runtime_fail("matrix inverse requires a nonsingular matrix");
        }
        if (pivot != column) {
            for (int64_t j = 0; j < width; ++j) {
                double temp = work[column * width + j];
                work[column * width + j] = work[pivot * width + j];
                work[pivot * width + j] = temp;
            }
        }
        double divisor = work[column * width + column];
        for (int64_t j = 0; j < width; ++j)
            work[column * width + j] /= divisor;
        for (int64_t row = 0; row < rows; ++row) {
            if (row == column) continue;
            double factor = work[row * width + column];
            for (int64_t j = 0; j < width; ++j)
                work[row * width + j] -= factor * work[column * width + j];
        }
    }
    for (int64_t row = 0; row < rows; ++row)
        for (int64_t column = 0; column < rows; ++column)
            output[row * rows + column] = work[row * width + rows + column];
    free(work);
    (void)count;
}

int32_t vy_cartesian_state_is_valid(double rx, double ry, double rz,
                                    double vx, double vy, double vz) {
    if (!isfinite(rx) || !isfinite(ry) || !isfinite(rz) ||
        !isfinite(vx) || !isfinite(vy) || !isfinite(vz))
        return 0;

    double radius_squared = rx * rx + ry * ry + rz * rz;
    double speed_squared = vx * vx + vy * vy + vz * vz;
    if (!isfinite(radius_squared) || radius_squared <= 0.0 ||
        !isfinite(speed_squared))
        return 0;

    double hx = ry * vz - rz * vy;
    double hy = rz * vx - rx * vz;
    double hz = rx * vy - ry * vx;
    double angular_momentum_squared = hx * hx + hy * hy + hz * hz;
    if (!isfinite(angular_momentum_squared) || angular_momentum_squared <= 0.0)
        return 0;

    double radius = sqrt(radius_squared);
    double energy = 0.5 * speed_squared - VY_MU_EARTH / radius;
    if (!isfinite(energy) || energy >= 0.0)
        return 0;

    double ex = (vy * hz - vz * hy) / VY_MU_EARTH - rx / radius;
    double ey = (vz * hx - vx * hz) / VY_MU_EARTH - ry / radius;
    double ez = (vx * hy - vy * hx) / VY_MU_EARTH - rz / radius;
    double eccentricity_squared = ex * ex + ey * ey + ez * ez;
    if (!isfinite(eccentricity_squared) || eccentricity_squared < 0.0)
        return 0;

    return sqrt(eccentricity_squared) < 1.0;
}

void vy_cartesian_state_check(double rx, double ry, double rz,
                              double vx, double vy, double vz) {
    if (!vy_cartesian_state_is_valid(rx, ry, rz, vx, vy, vz)) {
        fprintf(stderr,
                "Runtime error: CartesianState requires finite ECI vectors describing a non-radial bound ellipse\n");
        abort();
    }
}

double vy_kepler_solve(double M, double e) {
    if (e < 1e-4) return M;
    double E = M + e * sin(M);
    for (int k = 0; k < 10; ++k) {
        double f = E - e * sin(E) - M;
        double f_prime = 1.0 - e * cos(E);
        double delta = f / f_prime;
        E -= delta;
        if (fabs(delta) < 1e-12) break;
    }
    return E;
}

static int64_t walker_delta(int64_t num_sats, int64_t num_planes, int64_t f_phasing,
                            double altitude, double inclination, double* out_buffer) {
    if (num_sats <= 0 || num_planes <= 0 || altitude < 0.0) {
        return 0;
    }
    if (num_sats > INT64_MAX / 16) return 0;

    const double mu = VY_MU_EARTH;
    (void)mu;
    const double a = 6378137.0 + altitude;
    const double e = 0.001; // Circular / near-circular default
    const int64_t sats_per_plane = num_sats / num_planes;
    if (sats_per_plane <= 0) return 0;

    int64_t count = 0;
    for (int64_t p = 0; p < num_planes; ++p) {
        const double raan = (2.0 * M_PI * p) / (double)num_planes;
        for (int64_t s = 0; s < sats_per_plane; ++s) {
            const int64_t idx = p * sats_per_plane + s;
            if (idx >= num_sats) break;

            // Walker phasing: delta M between planes is 2*pi * f_phasing / num_sats
            double M0 = (2.0 * M_PI * s) / (double)sats_per_plane +
                        (2.0 * M_PI * p * (double)f_phasing) / (double)num_sats;
            M0 = fmod(M0, 2.0 * M_PI);
            if (M0 < 0.0) M0 += 2.0 * M_PI;

            if (out_buffer) {
                double* row = out_buffer + idx * 16;
                // 0 to 6: Orbit [a, e, i, raan, argp, M0, t0]
                row[0] = a;
                row[1] = e;
                row[2] = inclination;
                row[3] = raan;
                row[4] = 0.0; // argp
                row[5] = M0;
                row[6] = 0.0; // t0
                // 7: mass
                row[7] = 100.0;
                // 8: drag coefficient
                row[8] = 2.2;
                // 9: attitude kind (0 = Nadir)
                row[9] = 0.0;
                // 10: attitude target index
                row[10] = 0.0;
                // 11: sensor present (0 = None)
                row[11] = 0.0;
                // 12: sensor range limit (m)
                row[12] = 10000000.0;
                // 13: sensor FOV kind
                row[13] = 0.0;
                // 14: sensor FOV param
                row[14] = 0.0;
                // 15: label_id
                row[15] = (double)idx;
            }
            count++;
        }
    }
    return count;
}

int64_t vy_walker_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                        double altitude, double inclination, double* out_buffer) {
    return walker_delta(num_sats, num_planes, f_phasing, altitude, inclination, out_buffer);
}

int64_t vy_walker_delta_dsl(int64_t num_sats, int64_t num_planes,
                            double altitude, double inclination, double* out_buffer) {
    return walker_delta(num_sats, num_planes, 0, altitude, inclination, out_buffer);
}

int64_t vy_walk_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                      double altitude, double inclination, double* out_buffer) {
    return vy_walker_delta(num_sats, num_planes, f_phasing, altitude, inclination, out_buffer);
}

static int64_t load_tle(const char* path, double* out_buffer, int64_t capacity) {
    if (!path) return 0;
    FILE* f = fopen(path, "r");
    if (!f) return 0;

    char line1[256];
    char line2[256];
    int64_t sat_count = 0;
    const double mu = VY_MU_EARTH;

    while (fgets(line1, sizeof(line1), f)) {
        // Strip trailing newlines
        size_t l1 = strlen(line1);
        while (l1 > 0 && (line1[l1 - 1] == '\r' || line1[l1 - 1] == '\n')) {
            line1[--l1] = '\0';
        }

        // If line is header (doesn't start with '1 '), advance
        if (line1[0] != '1' || line1[1] != ' ') {
            continue;
        }

        if (!fgets(line2, sizeof(line2), f)) {
            break;
        }
        size_t l2 = strlen(line2);
        while (l2 > 0 && (line2[l2 - 1] == '\r' || line2[l2 - 1] == '\n')) {
            line2[--l2] = '\0';
        }

        if (line2[0] != '2' || line2[1] != ' ') {
            continue;
        }

        // Parse line 2:
        // 2 NNNNN III.IIII RRR.RRRR EEEEEEE PPP.PPPP MMM.MMMM NN.NNNNNNNN
        double inc_deg = 0.0, raan_deg = 0.0, argp_deg = 0.0, m0_deg = 0.0, mm_rev_per_day = 0.0;
        char ecc_str[16] = {0};

        // Extract using substrings according to TLE spec
        if (l2 >= 63) {
            char buf[32];

            // Inclination: cols 8-15
            snprintf(buf, sizeof(buf), "%.8s", line2 + 8);
            inc_deg = strtod(buf, NULL);

            // RAAN: cols 17-24
            snprintf(buf, sizeof(buf), "%.8s", line2 + 17);
            raan_deg = strtod(buf, NULL);

            // Eccentricity: cols 26-32 (assumed leading decimal)
            snprintf(buf, sizeof(buf), "0.%.7s", line2 + 26);
            double ecc = strtod(buf, NULL);

            // Arg of Perigee: cols 34-41
            snprintf(buf, sizeof(buf), "%.8s", line2 + 34);
            argp_deg = strtod(buf, NULL);

            // Mean Anomaly: cols 43-50
            snprintf(buf, sizeof(buf), "%.8s", line2 + 43);
            m0_deg = strtod(buf, NULL);

            // Mean Motion: cols 52-62
            snprintf(buf, sizeof(buf), "%.11s", line2 + 52);
            mm_rev_per_day = strtod(buf, NULL);

            if (mm_rev_per_day > 0.0) {
                // Convert mean motion to rad/s
                double n = mm_rev_per_day * (2.0 * M_PI / 86400.0);
                double a = cbrt(mu / (n * n));
                double i_rad = inc_deg * (M_PI / 180.0);
                double raan_rad = raan_deg * (M_PI / 180.0);
                double argp_rad = argp_deg * (M_PI / 180.0);
                double m0_rad = m0_deg * (M_PI / 180.0);

                if (out_buffer && sat_count < capacity) {
                    double* row = out_buffer + sat_count * 16;
                    row[0] = a;
                    row[1] = ecc;
                    row[2] = i_rad;
                    row[3] = raan_rad;
                    row[4] = argp_rad;
                    row[5] = m0_rad;
                    row[6] = 0.0; // t0
                    row[7] = 100.0;
                    row[8] = 2.2;
                    row[9] = 0.0;
                    row[10] = 0.0;
                    row[11] = 0.0;
                    row[12] = 10000000.0;
                    row[13] = 0.0;
                    row[14] = 0.0;
                    row[15] = (double)sat_count;
                }
                sat_count++;
            }
        }
    }

    fclose(f);
    if (out_buffer && sat_count > capacity) {
        fprintf(stderr, "Runtime error: TLE file changed while it was being loaded\n");
        abort();
    }
    return sat_count;
}

int64_t vy_load_tle(const char* path, double* out_buffer) {
    return load_tle(path, out_buffer, INT64_MAX);
}

int64_t vy_load_tle_bounded(const char* path, double* out_buffer, int64_t capacity) {
    return load_tle(path, out_buffer, capacity);
}

static int64_t load_ground_stations(const char* path, double* out_buffer,
                                    int64_t capacity) {
    if (!path) return 0;
    FILE* f = fopen(path, "r");
    if (!f) return 0;

    char line[256];
    int64_t stn_count = 0;

    while (fgets(line, sizeof(line), f)) {
        // Skip comments and empty lines
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') {
            continue;
        }

        // Format: lat, lon, alt, min_el, [label]
        double lat_deg = 0.0, lon_deg = 0.0, alt_m = 0.0, min_el_deg = 10.0;
        int parsed = sscanf(line, "%lf,%lf,%lf,%lf", &lat_deg, &lon_deg, &alt_m, &min_el_deg);
        if (parsed < 2) {
            // Try whitespace separated
            parsed = sscanf(line, "%lf %lf %lf %lf", &lat_deg, &lon_deg, &alt_m, &min_el_deg);
        }

        if (parsed >= 2) {
            if (out_buffer && stn_count < capacity) {
                double* row = out_buffer + stn_count * 5;
                row[0] = lat_deg * (M_PI / 180.0);
                row[1] = lon_deg * (M_PI / 180.0);
                row[2] = (parsed >= 3) ? alt_m : 0.0;
                row[3] = (parsed >= 4) ? min_el_deg * (M_PI / 180.0) : (10.0 * M_PI / 180.0);
                row[4] = (double)stn_count;
            }
            stn_count++;
        }
    }

    fclose(f);
    if (out_buffer && stn_count > capacity) {
        fprintf(stderr, "Runtime error: ground-station file changed while it was being loaded\n");
        abort();
    }
    return stn_count;
}

int64_t vy_load_ground_stations(const char* path, double* out_buffer) {
    return load_ground_stations(path, out_buffer, INT64_MAX);
}

int64_t vy_load_ground_stations_bounded(const char* path, double* out_buffer,
                                        int64_t capacity) {
    return load_ground_stations(path, out_buffer, capacity);
}
