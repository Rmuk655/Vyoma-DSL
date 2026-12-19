#include "vyoma_rt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <float.h>

static const double VY_MU_EARTH = 3.986004418e14;

void vy_print_i64(int64_t v) {
    printf("%ld\n", (long)v);
}

void vy_print_f64(double v) {
    // Anything that %.6f would print as 0.000000 or -0.000000 prints as 0.0.
    if (fabs(v) < 5e-7) {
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

// Days from 1970-01-01 to the given Gregorian date (H. Hinnant's days_from_civil).
static int64_t days_from_civil(int64_t y, int64_t m, int64_t d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

// Seconds since J2000 (2000-01-01T12:00:00Z) for a date and time of day.
static double seconds_since_j2000(int64_t year, int64_t month, int64_t day,
                                  double seconds_of_day) {
    int64_t days = days_from_civil(year, month, day) - days_from_civil(2000, 1, 1);
    return (double)days * 86400.0 + seconds_of_day - 43200.0;
}

double vy_epoch_parse(const char* iso8601) {
    if (!iso8601) return 0.0;
    int year = 2000, month = 1, day = 1, hour = 12, min = 0;
    double sec = 0.0;
    sscanf(iso8601, "%d-%d-%dT%d:%d:%lf", &year, &month, &day, &hour, &min, &sec);
    return seconds_since_j2000(year, month, day,
                               (double)hour * 3600.0 + (double)min * 60.0 + sec);
}

// IAU-1980 nutation series (Seidelmann 1982), 106 terms, the table GMAT reads
// from data/planetary_coeff/NUTATION.DAT. Per row: multipliers of l, l', F,
// D, Omega; then dpsi = (A + B*T) sin(arg) and deps = (C + D*T) cos(arg),
// in units of 0.0001 arcsec.
static const double VY_NUT80[106][9] = {
    {0, 0, 0, 0, 1, -171996, -174.2, 92025, 8.9},
    {0, 0, 2, -2, 2, -13187, -1.6, 5736, -3.1},
    {0, 0, 2, 0, 2, -2274, -0.2, 977, -0.5},
    {0, 0, 0, 0, 2, 2062, 0.2, -895, 0.5},
    {0, 1, 0, 0, 0, 1426, -3.4, 54, -0.1},
    {1, 0, 0, 0, 0, 712, 0.1, -7, 0},
    {0, 1, 2, -2, 2, -517, 1.2, 224, -0.6},
    {0, 0, 2, 0, 1, -386, -0.4, 200, 0},
    {1, 0, 2, 0, 2, -301, 0, 129, -0.1},
    {0, -1, 2, -2, 2, 217, -0.5, -95, 0.3},
    {1, 0, 0, -2, 0, -158, 0, -1, 0},
    {0, 0, 2, -2, 1, 129, 0.1, -70, 0},
    {-1, 0, 2, 0, 2, 123, 0, -53, 0},
    {1, 0, 0, 0, 1, 63, 0.1, -33, 0},
    {0, 0, 0, 2, 0, 63, 0, -2, 0},
    {-1, 0, 2, 2, 2, -59, 0, 26, 0},
    {-1, 0, 0, 0, 1, -58, -0.1, 32, 0},
    {1, 0, 2, 0, 1, -51, 0, 27, 0},
    {2, 0, 0, -2, 0, 48, 0, 1, 0},
    {-2, 0, 2, 0, 1, 46, 0, -24, 0},
    {0, 0, 2, 2, 2, -38, 0, 16, 0},
    {2, 0, 2, 0, 2, -31, 0, 13, 0},
    {2, 0, 0, 0, 0, 29, 0, -1, 0},
    {1, 0, 2, -2, 2, 29, 0, -12, 0},
    {0, 0, 2, 0, 0, 26, 0, -1, 0},
    {0, 0, 2, -2, 0, -22, 0, 0, 0},
    {-1, 0, 2, 0, 1, 21, 0, -10, 0},
    {0, 2, 0, 0, 0, 17, -0.1, 0, 0},
    {0, 2, 2, -2, 2, -16, 0.1, 7, 0},
    {-1, 0, 0, 2, 1, 16, 0, -8, 0},
    {0, 1, 0, 0, 1, -15, 0, 9, 0},
    {1, 0, 0, -2, 1, -13, 0, 7, 0},
    {0, -1, 0, 0, 1, -12, 0, 6, 0},
    {2, 0, -2, 0, 0, 11, 0, 0, 0},
    {-1, 0, 2, 2, 1, -10, 0, 5, 0},
    {1, 0, 2, 2, 2, -8, 0, 3, 0},
    {0, -1, 2, 0, 2, -7, 0, 3, 0},
    {0, 0, 2, 2, 1, -7, 0, 3, 0},
    {1, 1, 0, -2, 0, -7, 0, 0, 0},
    {0, 1, 2, 0, 2, 7, 0, -3, 0},
    {-2, 0, 0, 2, 1, -6, 0, 3, 0},
    {0, 0, 0, 2, 1, -6, 0, 3, 0},
    {2, 0, 2, -2, 2, 6, 0, -3, 0},
    {1, 0, 0, 2, 0, 6, 0, 0, 0},
    {1, 0, 2, -2, 1, 6, 0, -3, 0},
    {0, 0, 0, -2, 1, -5, 0, 3, 0},
    {0, -1, 2, -2, 1, -5, 0, 3, 0},
    {2, 0, 2, 0, 1, -5, 0, 3, 0},
    {1, -1, 0, 0, 0, 5, 0, 0, 0},
    {1, 0, 0, -1, 0, -4, 0, 0, 0},
    {0, 0, 0, 1, 0, -4, 0, 0, 0},
    {0, 1, 0, -2, 0, -4, 0, 0, 0},
    {1, 0, -2, 0, 0, 4, 0, 0, 0},
    {2, 0, 0, -2, 1, 4, 0, -2, 0},
    {0, 1, 2, -2, 1, 4, 0, -2, 0},
    {1, 1, 0, 0, 0, -3, 0, 0, 0},
    {1, -1, 0, -1, 0, -3, 0, 0, 0},
    {-1, -1, 2, 2, 2, -3, 0, 1, 0},
    {0, -1, 2, 2, 2, -3, 0, 1, 0},
    {1, -1, 2, 0, 2, -3, 0, 1, 0},
    {3, 0, 2, 0, 2, -3, 0, 1, 0},
    {-2, 0, 2, 0, 2, -3, 0, 1, 0},
    {1, 0, 2, 0, 0, 3, 0, 0, 0},
    {-1, 0, 2, 4, 2, -2, 0, 1, 0},
    {1, 0, 0, 0, 2, -2, 0, 1, 0},
    {-1, 0, 2, -2, 1, -2, 0, 1, 0},
    {0, -2, 2, -2, 1, -2, 0, 1, 0},
    {-2, 0, 0, 0, 1, -2, 0, 1, 0},
    {2, 0, 0, 0, 1, 2, 0, -1, 0},
    {3, 0, 0, 0, 0, 2, 0, 0, 0},
    {1, 1, 2, 0, 2, 2, 0, -1, 0},
    {0, 0, 2, 1, 2, 2, 0, -1, 0},
    {1, 0, 0, 2, 1, -1, 0, 0, 0},
    {1, 0, 2, 2, 1, -1, 0, 1, 0},
    {1, 1, 0, -2, 1, -1, 0, 0, 0},
    {0, 1, 0, 2, 0, -1, 0, 0, 0},
    {0, 1, 2, -2, 0, -1, 0, 0, 0},
    {0, 1, -2, 2, 0, -1, 0, 0, 0},
    {1, 0, -2, 2, 0, -1, 0, 0, 0},
    {1, 0, -2, -2, 0, -1, 0, 0, 0},
    {1, 0, 2, -2, 0, -1, 0, 0, 0},
    {1, 0, 0, -4, 0, -1, 0, 0, 0},
    {2, 0, 0, -4, 0, -1, 0, 0, 0},
    {0, 0, 2, 4, 2, -1, 0, 0, 0},
    {0, 0, 2, -1, 2, -1, 0, 0, 0},
    {-2, 0, 2, 4, 2, -1, 0, 1, 0},
    {2, 0, 2, 2, 2, -1, 0, 0, 0},
    {0, -1, 2, 0, 1, -1, 0, 0, 0},
    {0, 0, -2, 0, 1, -1, 0, 0, 0},
    {0, 0, 4, -2, 2, 1, 0, 0, 0},
    {0, 1, 0, 0, 2, 1, 0, 0, 0},
    {1, 1, 2, -2, 2, 1, 0, -1, 0},
    {3, 0, 2, -2, 2, 1, 0, 0, 0},
    {-2, 0, 2, 2, 2, 1, 0, -1, 0},
    {-1, 0, 0, 0, 2, 1, 0, -1, 0},
    {0, 0, -2, 2, 1, 1, 0, 0, 0},
    {0, 1, 2, 0, 1, 1, 0, 0, 0},
    {-1, 0, 4, 0, 2, 1, 0, 0, 0},
    {2, 1, 0, -2, 0, 1, 0, 0, 0},
    {2, 0, 0, 2, 0, 1, 0, 0, 0},
    {2, 0, 2, -2, 1, 1, 0, -1, 0},
    {2, 0, -2, 0, 1, 1, 0, 0, 0},
    {1, -1, 0, -2, 0, 1, 0, 0, 0},
    {-1, 0, 0, 1, 1, 1, 0, 0, 0},
    {-1, -1, 0, 2, 1, 1, 0, 0, 0},
    {0, 1, 0, 1, 0, 1, 0, 0, 0},
};

#define VY_ARCSEC (M_PI / (180.0 * 3600.0))

// a = b * a for 3x3 matrices.
static void mat3_premul(const double b[3][3], double a[3][3]) {
    double r[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r[i][j] = b[i][0] * a[0][j] + b[i][1] * a[1][j] + b[i][2] * a[2][j];
    memcpy(a, r, sizeof(r));
}

// a = R_axis(angle) * a, with the frame-rotation matrices
// R1 = [[1,0,0],[0,c,s],[0,-s,c]], R2 = [[c,0,-s],[0,1,0],[s,0,c]],
// R3 = [[c,s,0],[-s,c,0],[0,0,1]].
static void rotate_frame(int axis, double angle, double a[3][3]) {
    const double c = cos(angle), s = sin(angle);
    double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const int i = (axis + 1) % 3, j = (axis + 2) % 3;
    r[i][i] = c; r[i][j] = s;
    r[j][i] = -s; r[j][j] = c;
    mat3_premul(r, a);
}

// Optional IERS Earth orientation data (polar motion xp, yp and UT1-UTC),
// read from an IERS C04 file in the format GMAT uses (its EOP_FILE,
// data/planetary_coeff/eopc04_08.62-now). The file is named by the
// VYOMA_EOP_FILE environment variable or, when that is unset, by the path the
// driver's --eop flag builds into the program. Without a file no Earth
// orientation data is applied.
static const char* vy_eop_builtin_path;
static int vy_eop_state;      // 0 = not loaded, 1 = loaded, 2 = no file
static int vy_eop_lock;
static int64_t vy_eop_count;
static double* vy_eop_rows;   // per row: MJD (0h UTC), xp ("), yp ("), UT1-UTC (s)

void vy_eop_set_path(const char* path) {
    vy_eop_builtin_path = path;
}

static void eop_load(void) {
    const char* path = getenv("VYOMA_EOP_FILE");
    if (!path || !*path) path = vy_eop_builtin_path;
    if (!path || !*path) {
        vy_eop_state = 2;
        return;
    }
    FILE* f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "Runtime error: cannot open Earth orientation file %s\n", path);
        exit(1);
    }
    char line[512];
    int64_t capacity = 0;
    while (fgets(line, sizeof(line), f)) {
        int year, month, day;
        double mjd, xp, yp, dut1;
        if (sscanf(line, "%d %d %d %lf %lf %lf %lf", &year, &month, &day, &mjd, &xp, &yp,
                   &dut1) != 7 || year < 1900 || month < 1 || month > 12)
            continue;
        if (vy_eop_count == capacity) {
            capacity = capacity ? capacity * 2 : 32768;
            double* grown = realloc(vy_eop_rows, (size_t)capacity * 4 * sizeof(double));
            if (!grown) {
                fprintf(stderr, "Runtime error: out of memory reading %s\n", path);
                exit(1);
            }
            vy_eop_rows = grown;
        }
        double* row = vy_eop_rows + vy_eop_count * 4;
        if (vy_eop_count > 0 && mjd <= row[-4]) continue;  // rows must be in date order
        row[0] = mjd; row[1] = xp; row[2] = yp; row[3] = dut1;
        vy_eop_count++;
    }
    fclose(f);
    if (vy_eop_count == 0) {
        fprintf(stderr, "Runtime error: %s holds no Earth orientation rows\n", path);
        exit(1);
    }
    vy_eop_state = 1;
}

// Polar motion (radians) and UT1-UTC (seconds) at MJD (UTC), interpolated
// linearly between daily rows; outside the file the nearest row is used.
// Returns 0 when no Earth orientation file is in use.
static int eop_at(double mjd, double* xp, double* yp, double* dut1) {
    if (__atomic_load_n(&vy_eop_state, __ATOMIC_ACQUIRE) == 0) {
        while (__atomic_test_and_set(&vy_eop_lock, __ATOMIC_ACQUIRE)) {}
        if (vy_eop_state == 0) {
            eop_load();
            __atomic_thread_fence(__ATOMIC_RELEASE);
        }
        __atomic_clear(&vy_eop_lock, __ATOMIC_RELEASE);
    }
    if (vy_eop_state != 1) return 0;
    const double* r = vy_eop_rows;
    int64_t n = vy_eop_count;
    if (mjd <= r[0] || n == 1) {
        *xp = r[1]; *yp = r[2]; *dut1 = r[3];
    } else if (mjd >= r[(n - 1) * 4]) {
        r += (n - 1) * 4;
        *xp = r[1]; *yp = r[2]; *dut1 = r[3];
    } else {
        int64_t lo = 0, hi = n - 1;
        while (hi - lo > 1) {
            int64_t mid = lo + (hi - lo) / 2;
            if (r[mid * 4] <= mjd) lo = mid; else hi = mid;
        }
        const double* a = r + lo * 4;
        const double* b = r + hi * 4;
        const double w = (mjd - a[0]) / (b[0] - a[0]);
        double next = b[3];
        // A leap second between the rows steps UT1-UTC by 1 s; interpolate
        // the continuous part and keep the step at the day boundary.
        if (next - a[3] > 0.5) next -= 1.0;
        else if (next - a[3] < -0.5) next += 1.0;
        *xp = a[1] + w * (b[1] - a[1]);
        *yp = a[2] + w * (b[2] - a[2]);
        *dut1 = a[3] + w * (next - a[3]);
    }
    *xp *= VY_ARCSEC;
    *yp *= VY_ARCSEC;
    return 1;
}

// Row-major rotation from the J2000 mean equator and equinox (ECI) to
// Earth-fixed (ECEF): M = W R3(GAST) N P, the FK5 reduction GMAT's EarthFixed
// uses. W (polar motion) and UT1-UTC are applied only when an Earth
// orientation file is in use (see eop_at); without one W is the identity.
//   P = R3(-z) R2(theta) R3(-zeta): IAU-1976 precession (Lieske et al. 1977).
//   N = R1(-(eps + deps)) R3(-dpsi) R1(eps): IAU-1980 nutation, mean
//       obliquity eps of Lieske et al. 1977.
//   GAST = GMST (IAU-1982, Aoki et al. 1982) + dpsi cos(eps)
//          + 0.00264" sin(Omega) + 0.000063" sin(2 Omega) (IAU 1994).
// t is seconds since J2000 (UTC) and is used as TT: TT-UTC (about 69 s) is not
// applied. Without an Earth orientation file t is also used as UT1; with one,
// UT1 = t + (UT1-UTC) sets the Earth rotation angle.
void vy_frame_matrix(double t, double* out) {
    double xp = 0.0, yp = 0.0, dut1 = 0.0;
    const int use_eop = eop_at(51544.5 + t / 86400.0, &xp, &yp, &dut1);
    const double days = t / 86400.0;
    const double T = days / 36525.0;
    const double ut1_days = use_eop ? (t + dut1) / 86400.0 : days;

    // Delaunay arguments (radians), IAU-1980 expressions.
    const double turn = 1296000.0;
    const double l = (fmod(485866.733 + (715922.633 + (31.310 + 0.064 * T) * T) * T, turn) +
                      fmod(1325.0 * T, 1.0) * turn) * VY_ARCSEC;
    const double lp = (fmod(1287099.804 + (1292581.224 + (-0.577 - 0.012 * T) * T) * T, turn) +
                       fmod(99.0 * T, 1.0) * turn) * VY_ARCSEC;
    const double F = (fmod(335778.877 + (295263.137 + (-13.257 + 0.011 * T) * T) * T, turn) +
                      fmod(1342.0 * T, 1.0) * turn) * VY_ARCSEC;
    const double D = (fmod(1072261.307 + (1105601.328 + (-6.891 + 0.019 * T) * T) * T, turn) +
                      fmod(1236.0 * T, 1.0) * turn) * VY_ARCSEC;
    const double Om = (fmod(450160.280 + (-482890.539 + (7.455 + 0.008 * T) * T) * T, turn) +
                       fmod(-5.0 * T, 1.0) * turn) * VY_ARCSEC;

    double dpsi = 0.0, deps = 0.0;
    for (int k = 105; k >= 0; k--) {  // smallest terms first
        const double* n = VY_NUT80[k];
        const double arg = n[0] * l + n[1] * lp + n[2] * F + n[3] * D + n[4] * Om;
        dpsi += (n[5] + n[6] * T) * sin(arg);
        deps += (n[7] + n[8] * T) * cos(arg);
    }
    dpsi *= 1e-4 * VY_ARCSEC;
    deps *= 1e-4 * VY_ARCSEC;

    const double eps = (84381.448 + (-46.8150 + (-0.00059 + 0.001813 * T) * T) * T) * VY_ARCSEC;
    const double zeta = (2306.2181 + (0.30188 + 0.017998 * T) * T) * T * VY_ARCSEC;
    const double z = (2306.2181 + (1.09468 + 0.018203 * T) * T) * T * VY_ARCSEC;
    const double theta = (2004.3109 + (-0.42665 - 0.041833 * T) * T) * T * VY_ARCSEC;

    double gmst = fmod(280.46061837 + 360.98564736629 * ut1_days +
                       (0.000387933 - T / 38710000.0) * T * T, 360.0);
    if (gmst < 0.0) gmst += 360.0;
    const double gast = gmst * (M_PI / 180.0) + dpsi * cos(eps) +
                        (0.00264 * sin(Om) + 0.000063 * sin(2.0 * Om)) * VY_ARCSEC;

    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    rotate_frame(2, -zeta, m);
    rotate_frame(1, theta, m);
    rotate_frame(2, -z, m);
    rotate_frame(0, eps, m);
    rotate_frame(2, -dpsi, m);
    rotate_frame(0, -(eps + deps), m);
    rotate_frame(2, gast, m);
    if (use_eop) {
        // W = R1(-yp) R2(-xp): pseudo Earth-fixed to ITRF (IERS 2010, s' omitted).
        rotate_frame(1, -xp, m);
        rotate_frame(0, -yp, m);
    }
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            out[3 * i + j] = m[i][j];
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

int32_t vy_str_eq(const char* a, int64_t a_len, const char* b, int64_t b_len) {
    return a_len == b_len && (a_len == 0 || memcmp(a, b, (size_t)a_len) == 0);
}

void vy_div_zero(int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: division by zero at line %d, col %d\n", line, col);
    exit(1);
}

void vy_array_size_fail(int64_t size, int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: array size %ld is negative or too large at line %d, col %d\n",
            (long)size, line, col);
    exit(1);
}

void vy_zero_vector_fail(int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: unit() of a zero-length vector at line %d, col %d\n", line, col);
    exit(1);
}

void vy_step_fail(int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: TimeGrid step must be positive at line %d, col %d\n", line, col);
    exit(1);
}

void vy_eccentricity_fail(int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: Keplerian eccentricity e must satisfy 0 <= e < 1 at line %d, col %d\n",
            line, col);
    exit(1);
}

void vy_int_overflow_fail(int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: Int overflow at line %d, col %d\n", line, col);
    exit(1);
}

// Latitude and min_elevation must lie in [-90deg, 90deg] and longitude in
// [-360deg, 360deg], the bounds the checker applies to constants. field uses
// the ground row layout: 0 latitude, 1 longitude, 3 min_elevation.
void vy_ground_angle_check(int64_t field, double radians, int32_t line, int32_t col) {
    const double degrees = radians * (180.0 / M_PI);
    const double limit = field == 1 ? 360.0 : 90.0;
    if (fabs(degrees) <= limit + 1e-9) return;
    const char* name = field == 0 ? "latitude" : field == 1 ? "longitude" : "min_elevation";
    fprintf(stderr, "Runtime error: %s %g deg must be within -%gdeg and %gdeg at line %d, col %d\n",
            name, degrees, limit, limit, line, col);
    exit(1);
}

static void ground_file_angle_check(const char* path, int64_t station, double lat_deg,
                                    double lon_deg, double min_el_deg) {
    const char* name = NULL;
    double value = 0.0, limit = 90.0;
    if (!(fabs(lat_deg) <= 90.0)) { name = "latitude"; value = lat_deg; }
    else if (!(fabs(lon_deg) <= 360.0)) { name = "longitude"; value = lon_deg; limit = 360.0; }
    else if (!(fabs(min_el_deg) <= 90.0)) { name = "min_elevation"; value = min_el_deg; }
    if (!name) return;
    fprintf(stderr, "Runtime error: %s: station %lld has %s %g deg, outside -%gdeg to %gdeg\n",
            path, (long long)(station + 1), name, value, limit, limit);
    exit(1);
}

// Asset labels. A row stores a label id: 0 for none, otherwise 1 + an index
// into this table of (pointer, length) pairs. Constructor labels point at the
// program's string constants; labels read from files are copied.
typedef struct {
    const char* p;
    int64_t len;
} vy_label;
static vy_label* vy_labels;
static int64_t vy_label_count, vy_label_capacity;
static const char** vy_label_constants;  // constant pointer per constructor label
static double* vy_label_constant_ids;
static int64_t vy_label_constant_count, vy_label_constant_capacity;
static int vy_label_lock;

static void label_lock(void) {
    while (__atomic_test_and_set(&vy_label_lock, __ATOMIC_ACQUIRE)) {}
}

static void label_unlock(void) {
    __atomic_clear(&vy_label_lock, __ATOMIC_RELEASE);
}

static void* label_grow(void* data, int64_t* capacity, size_t element) {
    int64_t next = *capacity ? *capacity * 2 : 64;
    void* grown = realloc(data, (size_t)next * element);
    if (!grown) runtime_fail("out of memory storing asset labels");
    *capacity = next;
    return grown;
}

// Caller holds the lock.
static double label_add(const char* p, int64_t len) {
    if (vy_label_count == vy_label_capacity)
        vy_labels = label_grow(vy_labels, &vy_label_capacity, sizeof(vy_label));
    vy_labels[vy_label_count].p = p;
    vy_labels[vy_label_count].len = len;
    return (double)++vy_label_count;
}

double vy_label_intern(const char* p, int64_t len) {
    label_lock();
    for (int64_t i = 0; i < vy_label_constant_count; i++) {
        if (vy_label_constants[i] == p) {
            double id = vy_label_constant_ids[i];
            label_unlock();
            return id;
        }
    }
    double id = label_add(p, len);
    if (vy_label_constant_count == vy_label_constant_capacity) {
        int64_t capacity = vy_label_constant_capacity;
        vy_label_constants = label_grow((void*)vy_label_constants, &capacity, sizeof(char*));
        vy_label_constant_ids = label_grow(vy_label_constant_ids, &vy_label_constant_capacity,
                                           sizeof(double));
    }
    vy_label_constants[vy_label_constant_count] = p;
    vy_label_constant_ids[vy_label_constant_count++] = id;
    label_unlock();
    return id;
}

// Copies a label read from a file and returns its id.
static double label_copy(const char* text, size_t len) {
    char* copy = malloc(len + 1);
    if (!copy) runtime_fail("out of memory storing asset labels");
    memcpy(copy, text, len);
    copy[len] = '\0';
    label_lock();
    double id = label_add(copy, (int64_t)len);
    label_unlock();
    return id;
}

// Label id for a generated name such as "station-3" (kind 0 "sat", 1
// "station"); each name is stored once and reused.
static double* vy_numbered_ids[2];
static int64_t vy_numbered_capacity[2];

static double label_numbered(int kind, int64_t number) {
    label_lock();
    double id = number < vy_numbered_capacity[kind] ? vy_numbered_ids[kind][number] : 0.0;
    label_unlock();
    if (id != 0.0) return id;
    char name[64];
    int len = snprintf(name, sizeof(name), "%s-%lld", kind == 0 ? "sat" : "station",
                       (long long)number);
    id = label_copy(name, (size_t)len);
    label_lock();
    while (number >= vy_numbered_capacity[kind]) {
        int64_t old = vy_numbered_capacity[kind];
        vy_numbered_ids[kind] = label_grow(vy_numbered_ids[kind], &vy_numbered_capacity[kind],
                                           sizeof(double));
        for (int64_t i = old; i < vy_numbered_capacity[kind]; i++) vy_numbered_ids[kind][i] = 0.0;
    }
    if (vy_numbered_ids[kind][number] == 0.0) vy_numbered_ids[kind][number] = id;
    id = vy_numbered_ids[kind][number];
    label_unlock();
    return id;
}

// Copies text without surrounding blanks; an empty result gives 0.
static double label_trimmed(const char* text) {
    while (*text == ' ' || *text == '\t') text++;
    size_t len = strlen(text);
    while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == '\t' ||
                       text[len - 1] == '\r' || text[len - 1] == '\n'))
        len--;
    return len ? label_copy(text, len) : 0.0;
}

// The text a label id names; an unknown id gives "". The text itself never
// moves, only the table does, so the entry is copied under the lock.
static vy_label label_find(double id) {
    vy_label label = {"", 0};
    if (!(id >= 1.0) || id != floor(id)) return label;
    label_lock();
    if ((int64_t)id <= vy_label_count) label = vy_labels[(int64_t)id - 1];
    label_unlock();
    return label;
}

const char* vy_label_ptr(double id) {
    return label_find(id).p;
}

int64_t vy_label_len(double id) {
    return label_find(id).len;
}

void vy_timegrid_order_fail(int32_t line, int32_t col) {
    fprintf(stderr, "Runtime error: TimeGrid start must be earlier than end at line %d, col %d\n",
            line, col);
    exit(1);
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
    // duration is a length, not an epoch, so a fixed tolerance is enough (7 / 0.07).
    double intervals = floor(duration / step + 1e-9);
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
    double largest = 0.0;
    for (int64_t k = 0; k < count; ++k)
        if (fabs(work[k]) > largest) largest = fabs(work[k]);
    const double tiny = (double)rows * DBL_EPSILON * largest;
    double determinant = 1.0;
    int sign = 1;
    for (int64_t column = 0; column < rows; ++column) {
        int64_t pivot = column;
        for (int64_t row = column + 1; row < rows; ++row)
            if (fabs(work[row * rows + column]) > fabs(work[pivot * rows + column]))
                pivot = row;
        double pivot_value = work[pivot * rows + column];
        if (fabs(pivot_value) <= tiny) {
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
    double largest = 0.0;
    for (int64_t k = 0; k < count; ++k)
        if (fabs(matrix[k]) > largest) largest = fabs(matrix[k]);
    const double tiny = (double)rows * DBL_EPSILON * largest;
    for (int64_t column = 0; column < rows; ++column) {
        int64_t pivot = column;
        for (int64_t row = column + 1; row < rows; ++row)
            if (fabs(work[row * width + column]) > fabs(work[pivot * width + column]))
                pivot = row;
        if (fabs(work[pivot * width + column]) <= tiny) {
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
    // Danby's starter converges for every e < 1; the old one did not near M = 0.
    double E = e > 0.8 ? M + 0.85 * e * (sin(M) < 0.0 ? -1.0 : 1.0) : M + e * sin(M);
    for (int k = 0; k < 50; ++k) {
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
    const double e = 0.0; // circular orbits at the requested altitude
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
                // 15: label id, "sat-<index>"
                row[15] = label_numbered(0, idx);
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
    // Arguments known only at run time get the same rules sema applies to constants.
    if (num_sats <= 0 || num_planes <= 0 || altitude <= 0.0 || num_sats % num_planes != 0) {
        fprintf(stderr,
                "Runtime error: WalkerDelta needs positive sats, planes and alt, with sats a "
                "multiple of planes (sats %lld, planes %lld)\n",
                (long long)num_sats, (long long)num_planes);
        exit(1);
    }
    return walker_delta(num_sats, num_planes, 0, altitude, inclination, out_buffer);
}

int64_t vy_walk_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                      double altitude, double inclination, double* out_buffer) {
    return vy_walker_delta(num_sats, num_planes, f_phasing, altitude, inclination, out_buffer);
}

static void strip_line_end(char* line) {
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n')) line[--n] = '\0';
}

// TLE mod-10 checksum: digits count their value, '-' counts 1; column 69 holds it.
static int tle_checksum_ok(const char* line) {
    if (strlen(line) < 69 || line[68] < '0' || line[68] > '9') return 1;  // no checksum given
    int sum = 0;
    for (int k = 0; k < 68; ++k) {
        if (line[k] >= '0' && line[k] <= '9') sum += line[k] - '0';
        else if (line[k] == '-') sum += 1;
    }
    return sum % 10 == line[68] - '0';
}

// Line 1 columns 19-32: epoch as YYDDD.DDDDDDDD (YY < 57 means 20YY). Seconds since J2000.
static double tle_epoch(const char* line1) {
    if (strlen(line1) < 32) return 0.0;
    char buf[16];
    snprintf(buf, sizeof(buf), "%.2s", line1 + 18);
    int yy = atoi(buf);
    snprintf(buf, sizeof(buf), "%.12s", line1 + 20);
    double day_of_year = strtod(buf, NULL);
    int64_t year = yy < 57 ? 2000 + yy : 1900 + yy;
    return seconds_since_j2000(year, 1, 1, 0.0) + (day_of_year - 1.0) * 86400.0;
}

static int64_t load_tle(const char* path, double* out_buffer, int64_t capacity) {
    if (!path) return 0;
    FILE* f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "Runtime error: cannot open %s\n", path);
        exit(1);
    }

    char line1[256];
    char line2[256];
    int64_t sat_count = 0;
    const double mu = VY_MU_EARTH;

    int have_line1 = 0;  // line1 already holds a line read as a possible line 2
    char name[256] = {0};  // title line before the record, if any: the label
    while (have_line1 || fgets(line1, sizeof(line1), f)) {
        have_line1 = 0;
        strip_line_end(line1);

        // If line is header (doesn't start with '1 '), advance
        if (line1[0] != '1' || line1[1] != ' ') {
            // 3LE title lines may start with "0 ".
            const char* title = (line1[0] == '0' && line1[1] == ' ') ? line1 + 2 : line1;
            snprintf(name, sizeof(name), "%s", line1[0] == '2' && line1[1] == ' ' ? "" : title);
            continue;
        }

        if (!fgets(line2, sizeof(line2), f)) {
            break;
        }
        strip_line_end(line2);
        size_t l2 = strlen(line2);

        if (line2[0] == '1' && line2[1] == ' ') {
            // Line 1 with no line 2: start again from this line.
            memcpy(line1, line2, sizeof(line1));
            have_line1 = 1;
            continue;
        }
        if (line2[0] != '2' || line2[1] != ' ') {
            continue;
        }
        if (!tle_checksum_ok(line1) || !tle_checksum_ok(line2)) {
            // Still loaded: a hand-edited TLE often has a stale checksum.
            fprintf(stderr, "warning: %s: TLE record with a wrong checksum\n", path);
        }
        if (strlen(line1) >= 7 && l2 >= 7 && strncmp(line1 + 2, line2 + 2, 5) != 0) {
            fprintf(stderr, "warning: %s: skipping a TLE record whose lines have different catalog numbers\n", path);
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
                    row[6] = tle_epoch(line1); // t0: epoch of the mean anomaly
                    row[7] = 100.0;
                    row[8] = 2.2;
                    row[9] = 0.0;
                    row[10] = 0.0;
                    row[11] = 0.0;
                    row[12] = 10000000.0;
                    row[13] = 0.0;
                    row[14] = 0.0;
                    double label = label_trimmed(name);
                    if (label == 0.0) {
                        // No title line: the catalog number (line 1 columns 3-7).
                        char catalog[8];
                        snprintf(catalog, sizeof(catalog), "%.5s", line1 + 2);
                        label = label_trimmed(catalog);
                    }
                    row[15] = label;
                }
                sat_count++;
            }
        }
        name[0] = '\0';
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

// JSON ground-station files: an array of objects, or an object whose first
// array member holds them, e.g.
//   [{"label": "Chennai", "latitude": 13.0, "longitude": 80.2,
//     "altitude": 6.0, "min_elevation": 10.0}]
// latitude, longitude and min_elevation are in degrees, altitude in metres;
// altitude defaults to 0 and min_elevation to 10. Other members are ignored.
typedef struct {
    const char* p;
    const char* end;
    const char* path;
} vy_json;

static void json_fail(const vy_json* j, const char* what) {
    fprintf(stderr, "Runtime error: %s: invalid ground-station JSON (%s)\n", j->path, what);
    exit(1);
}

static void json_ws(vy_json* j) {
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r'))
        j->p++;
}

static int json_peek(vy_json* j) {
    json_ws(j);
    return j->p < j->end ? (unsigned char)*j->p : -1;
}

static void json_expect(vy_json* j, char c) {
    if (json_peek(j) != c) {
        char what[24];
        snprintf(what, sizeof(what), "expected '%c'", c);
        json_fail(j, what);
    }
    j->p++;
}

// Reads a string; copies at most size-1 bytes of it into out (escapes kept raw).
static void json_string(vy_json* j, char* out, size_t size) {
    json_expect(j, '"');
    size_t n = 0;
    while (j->p < j->end && *j->p != '"') {
        if (*j->p == '\\' && j->p + 1 < j->end) j->p++;
        if (out && n + 1 < size) out[n++] = *j->p;
        j->p++;
    }
    if (j->p >= j->end) json_fail(j, "unterminated string");
    j->p++;
    if (out) out[n] = '\0';
}

static double json_number(vy_json* j) {
    json_ws(j);
    char* stop = NULL;
    double v = strtod(j->p, &stop);
    if (stop == j->p || stop > j->end) json_fail(j, "expected a number");
    j->p = stop;
    return v;
}

static void json_skip_value(vy_json* j) {
    int c = json_peek(j);
    if (c == '"') {
        json_string(j, NULL, 0);
    } else if (c == '[' || c == '{') {
        char close = c == '[' ? ']' : '}';
        j->p++;
        if (json_peek(j) == close) { j->p++; return; }
        for (;;) {
            if (close == '}') { json_string(j, NULL, 0); json_expect(j, ':'); }
            json_skip_value(j);
            if (json_peek(j) == ',') { j->p++; continue; }
            json_expect(j, close);
            return;
        }
    } else if (c == 't' || c == 'f' || c == 'n') {
        while (j->p < j->end && *j->p >= 'a' && *j->p <= 'z') j->p++;
    } else {
        json_number(j);
    }
}

static int64_t load_ground_stations_json(vy_json* j, double* out_buffer, int64_t capacity) {
    if (json_peek(j) == '{') {
        // Wrapper object: use its first array member.
        j->p++;
        for (;;) {
            json_string(j, NULL, 0);
            json_expect(j, ':');
            if (json_peek(j) == '[') break;
            json_skip_value(j);
            if (json_peek(j) != ',') json_fail(j, "no array of stations");
            j->p++;
        }
    }
    json_expect(j, '[');
    int64_t count = 0;
    if (json_peek(j) == ']') return 0;
    for (;;) {
        double lat = NAN, lon = NAN, alt = 0.0, min_el = 10.0;
        char label[256] = {0};
        json_expect(j, '{');
        if (json_peek(j) != '}') {
            for (;;) {
                char key[32];
                json_string(j, key, sizeof(key));
                json_expect(j, ':');
                if (strcmp(key, "label") == 0 && json_peek(j) == '"')
                    json_string(j, label, sizeof(label));
                else if (strcmp(key, "latitude") == 0) lat = json_number(j);
                else if (strcmp(key, "longitude") == 0) lon = json_number(j);
                else if (strcmp(key, "altitude") == 0) alt = json_number(j);
                else if (strcmp(key, "min_elevation") == 0) min_el = json_number(j);
                else json_skip_value(j);
                if (json_peek(j) == ',') { j->p++; continue; }
                break;
            }
        }
        json_expect(j, '}');
        if (isnan(lat) || isnan(lon)) json_fail(j, "a station has no latitude or longitude");
        ground_file_angle_check(j->path, count, lat, lon, min_el);
        if (out_buffer && count < capacity) {
            double* row = out_buffer + count * 5;
            row[0] = lat * (M_PI / 180.0);
            row[1] = lon * (M_PI / 180.0);
            row[2] = alt;
            row[3] = min_el * (M_PI / 180.0);
            double id = label_trimmed(label);
            row[4] = id != 0.0 ? id : label_numbered(1, count);
        }
        count++;
        if (json_peek(j) == ',') { j->p++; continue; }
        json_expect(j, ']');
        return count;
    }
}

static int64_t load_ground_stations(const char* path, double* out_buffer,
                                    int64_t capacity) {
    if (!path) return 0;
    FILE* f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "Runtime error: cannot open %s\n", path);
        exit(1);
    }

    int first = fgetc(f);
    while (first == ' ' || first == '\t' || first == '\n' || first == '\r') first = fgetc(f);
    if (first == '[' || first == '{') {
        // JSON: read the whole file.
        size_t size = 0, cap = 4096;
        char* text = malloc(cap);
        if (!text) runtime_fail("out of memory reading a ground-station file");
        text[size++] = (char)first;
        int c;
        while ((c = fgetc(f)) != EOF) {
            if (size + 1 >= cap) {
                cap *= 2;
                char* grown = realloc(text, cap);
                if (!grown) runtime_fail("out of memory reading a ground-station file");
                text = grown;
            }
            text[size++] = (char)c;
        }
        text[size] = '\0';
        fclose(f);
        vy_json j = {text, text + size, path};
        int64_t count = load_ground_stations_json(&j, out_buffer, capacity);
        free(text);
        if (out_buffer && count > capacity) {
            fprintf(stderr, "Runtime error: ground-station file changed while it was being loaded\n");
            abort();
        }
        return count;
    }
    rewind(f);

    char line[256];
    int64_t stn_count = 0;

    while (fgets(line, sizeof(line), f)) {
        // Skip comments and empty lines
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') {
            continue;
        }

        // Format: lat, lon, alt, min_el, [label]
        double lat_deg = 0.0, lon_deg = 0.0, alt_m = 0.0, min_el_deg = 10.0;
        int used = -1;  // characters before the optional label
        int parsed = sscanf(line, "%lf,%lf,%lf,%lf%n", &lat_deg, &lon_deg, &alt_m, &min_el_deg,
                            &used);
        if (parsed < 2) {
            // Try whitespace separated
            used = -1;
            parsed = sscanf(line, "%lf %lf %lf %lf%n", &lat_deg, &lon_deg, &alt_m, &min_el_deg,
                            &used);
        }

        if (parsed >= 2) {
            if (parsed < 4) min_el_deg = 10.0;
            ground_file_angle_check(path, stn_count, lat_deg, lon_deg, min_el_deg);
            if (out_buffer && stn_count < capacity) {
                double* row = out_buffer + stn_count * 5;
                row[0] = lat_deg * (M_PI / 180.0);
                row[1] = lon_deg * (M_PI / 180.0);
                row[2] = (parsed >= 3) ? alt_m : 0.0;
                row[3] = min_el_deg * (M_PI / 180.0);
                double id = 0.0;
                if (parsed == 4 && used >= 0) {
                    const char* rest = line + used;
                    while (*rest == ' ' || *rest == '\t') rest++;
                    if (*rest == ',') rest++;
                    id = label_trimmed(rest);
                }
                row[4] = id != 0.0 ? id : label_numbered(1, stn_count);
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
