#include "vyoma_rt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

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

int64_t vy_walker_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                        double altitude, double inclination, double* out_buffer) {
    if (num_sats <= 0 || num_planes <= 0 || altitude < 0.0) {
        return 0;
    }

    const double mu = 3.986004418e14;
    (void)mu;
    const double a = 6378137.0 + altitude;
    const double e = 0.001; // Circular / near-circular default
    const int sats_per_plane = num_sats / num_planes;
    if (sats_per_plane <= 0) return 0;

    int64_t count = 0;
    for (int p = 0; p < num_planes; ++p) {
        const double raan = (2.0 * M_PI * p) / (double)num_planes;
        for (int s = 0; s < sats_per_plane; ++s) {
            const int idx = p * sats_per_plane + s;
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

int64_t vy_walk_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                      double altitude, double inclination, double* out_buffer) {
    return vy_walker_delta(num_sats, num_planes, f_phasing, altitude, inclination, out_buffer);
}

int64_t vy_load_tle(const char* path, double* out_buffer) {
    if (!path) return 0;
    FILE* f = fopen(path, "r");
    if (!f) return 0;

    char line1[256];
    char line2[256];
    int64_t sat_count = 0;
    const double mu = 3.986004418e14;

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

                if (out_buffer) {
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
    return sat_count;
}

int64_t vy_load_ground_stations(const char* path, double* out_buffer) {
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
            if (out_buffer) {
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
    return stn_count;
}
