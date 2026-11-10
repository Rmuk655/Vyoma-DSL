#pragma once

#include <cmath>
#include <cstdint>

namespace vyoma::lowering {

// Physical and Geodetic Constants (WGS84 & Earth Gravitational Parameter)
inline constexpr double MU_EARTH = 3.986004418e14;       // m^3 / s^2
inline constexpr double WGS84_A = 6378137.0;             // semi-major axis (m)
inline constexpr double WGS84_F = 1.0 / 298.257223563;   // flattening
inline constexpr double WGS84_E2 = WGS84_F * (2.0 - WGS84_F); // eccentricity squared
inline constexpr double PI = 3.14159265358979323846;
inline constexpr double DEGREES_TO_RADIANS = PI / 180.0;
inline constexpr double SECONDS_PER_DAY = 86400.0;
inline constexpr double DEGREES_PER_REVOLUTION = 360.0;
inline constexpr double GMST_DEGREES_PER_DAY = 360.98564736629;
inline constexpr double GMST_J2000_DEGREES = 280.46061837;
inline constexpr double DEFAULT_GROUND_MIN_ELEVATION_DEGREES = 10.0;
inline constexpr double DEFAULT_TARGET_MIN_ELEVATION_DEGREES = 0.0;
inline constexpr double DEFAULT_SATELLITE_MASS = 100.0;
inline constexpr double DEFAULT_SATELLITE_DRAG_COEFFICIENT = 2.2;
// Tolerance for circular and equatorial orbit detection
inline constexpr double ORBIT_SINGULAR_EPSILON = 1.0e-12;

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;

    double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    double norm_sq() const { return dot(*this); }
    double norm() const { return std::sqrt(norm_sq()); }
    Vec3 sub(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 add(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 scale(double s) const { return {x * s, y * s, z * s}; }
    Vec3 cross(const Vec3& o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
};

struct OrbitElements {
    double a = 0.0;      // semi-major axis (m)
    double e = 0.0;      // eccentricity
    double i = 0.0;      // inclination (rad)
    double raan = 0.0;   // right ascension of ascending node (rad)
    double argp = 0.0;   // argument of periapsis (rad)
    double M0 = 0.0;     // mean anomaly at epoch t0 (rad)
    double t0 = 0.0;     // reference epoch (s since J2000)
};

struct OrbitPrepData {
    double a = 0.0;
    double e = 0.0;
    double n = 0.0;          // mean motion (rad/s)
    double sqrt_1_minus_e2 = 0.0;
    double cos_i = 0.0, sin_i = 0.0;
    double cos_raan = 0.0, sin_raan = 0.0;
    double cos_argp = 0.0, sin_argp = 0.0;
    double M0 = 0.0;
    double t0 = 0.0;
    int ecc_class = 0;       // 0: circular, 1: low, 2: moderate, 3: high
};

struct StationData {
    double lat = 0.0;        // rad
    double lon = 0.0;        // rad
    double alt = 0.0;        // m
    double min_el = 0.0;     // rad
    Vec3 ecef_pos;
    Vec3 up_vec;
    double sin_mask = 0.0;
    double sin2_mask = 0.0;
};

// Numeric Kernel API
OrbitPrepData orbit_prep(const OrbitElements& orb);
Vec3 orbit_eval(const OrbitPrepData& prep, double t);
Vec3 station_position(double lat, double lon, double alt);
Vec3 station_up_vector(double lat, double lon);
StationData station_prep(double lat, double lon, double alt, double min_el);
void gmst_rotation_matrix(double t_sec, double matrix[9]);
Vec3 rotate_vector(const double matrix[9], const Vec3& v);
double elevation_angle(const Vec3& sat_ecef, const Vec3& stn_ecef, const Vec3& stn_up);
double sin_elevation(const Vec3& sat_ecef, const Vec3& stn_ecef, const Vec3& stn_up);
bool elevation_check_fast(const Vec3& sat_ecef, const StationData& stn);
bool elevation_check_fast(const Vec3& sat_ecef, const Vec3& stn_ecef, const Vec3& stn_up, double min_el);

} // namespace vyoma::lowering
