#include "kernels.h"
#include <cmath>

namespace vyoma::lowering {

OrbitPrepData orbit_prep(const OrbitElements& orb) {
    OrbitPrepData p;
    p.a = orb.a;
    p.e = orb.e;
    p.M0 = orb.M0;
    p.t0 = orb.t0;

    // Mean motion n = sqrt(mu / a^3)
    p.n = std::sqrt(MU_EARTH / (orb.a * orb.a * orb.a));

    const double e2 = orb.e * orb.e;
    p.sqrt_1_minus_e2 = (orb.e < 1.0) ? std::sqrt(1.0 - e2) : 0.0;

    p.cos_i = std::cos(orb.i);
    p.sin_i = std::sin(orb.i);
    p.cos_raan = std::cos(orb.raan);
    p.sin_raan = std::sin(orb.raan);
    p.cos_argp = std::cos(orb.argp);
    p.sin_argp = std::sin(orb.argp);

    if (orb.e < 1e-4) {
        p.ecc_class = 0; // Circular
    } else if (orb.e < 0.1) {
        p.ecc_class = 1; // Low
    } else if (orb.e < 0.7) {
        p.ecc_class = 2; // Moderate
    } else {
        p.ecc_class = 3; // High
    }

    return p;
}

Vec3 orbit_eval(const OrbitPrepData& prep, double t) {
    const double dt = t - prep.t0;
    double M = std::fmod(prep.M0 + prep.n * dt, 2.0 * PI);
    if (M < 0.0) M += 2.0 * PI;

    double E = M;

    // Specialized Kepler Solver paths
    if (prep.ecc_class == 0) {
        // Circular: E = M exactly, 0 iterations
        E = M;
    } else {
        // Initial estimate E0 = M + e*sin(M)
        E = M + prep.e * std::sin(M);
        const int iterations = (prep.ecc_class == 1) ? 3 : (prep.ecc_class == 2) ? 6 : 10;

        for (int k = 0; k < iterations; ++k) {
            const double sE = std::sin(E);
            const double cE = std::cos(E);
            const double f = E - prep.e * sE - M;
            const double f_prime = 1.0 - prep.e * cE;
            E -= f / f_prime;
        }
    }

    // Perifocal coordinates
    const double cosE = std::cos(E);
    const double sinE = std::sin(E);

    const double xp = prep.a * (cosE - prep.e);
    const double yp = prep.a * prep.sqrt_1_minus_e2 * sinE;

    // Perifocal unit vectors P and Q in ECI
    // P = R3(-raan) R1(-i) R3(-argp) [1, 0, 0]^T
    const double Px = prep.cos_raan * prep.cos_argp - prep.sin_raan * prep.sin_argp * prep.cos_i;
    const double Py = prep.sin_raan * prep.cos_argp + prep.cos_raan * prep.sin_argp * prep.cos_i;
    const double Pz = prep.sin_argp * prep.sin_i;

    // Q = R3(-raan) R1(-i) R3(-argp) [0, 1, 0]^T
    const double Qx = -prep.cos_raan * prep.sin_argp - prep.sin_raan * prep.cos_argp * prep.cos_i;
    const double Qy = -prep.sin_raan * prep.sin_argp + prep.cos_raan * prep.cos_argp * prep.cos_i;
    const double Qz = prep.cos_argp * prep.sin_i;

    // ECI position vector r = xp * P + yp * Q
    return {
        xp * Px + yp * Qx,
        xp * Py + yp * Qy,
        xp * Pz + yp * Qz
    };
}

Vec3 station_position(double lat, double lon, double alt) {
    const double sinLat = std::sin(lat);
    const double cosLat = std::cos(lat);
    const double sinLon = std::sin(lon);
    const double cosLon = std::cos(lon);

    // Prime vertical radius of curvature N(phi)
    const double N = WGS84_A / std::sqrt(1.0 - WGS84_E2 * sinLat * sinLat);

    return {
        (N + alt) * cosLat * cosLon,
        (N + alt) * cosLat * sinLon,
        (N * (1.0 - WGS84_E2) + alt) * sinLat
    };
}

Vec3 station_up_vector(double lat, double lon) {
    const double cosLat = std::cos(lat);
    return {
        cosLat * std::cos(lon),
        cosLat * std::sin(lon),
        std::sin(lat)
    };
}

StationData station_prep(double lat, double lon, double alt, double min_el) {
    StationData s;
    s.lat = lat;
    s.lon = lon;
    s.alt = alt;
    s.min_el = min_el;
    s.ecef_pos = station_position(lat, lon, alt);
    s.up_vec = station_up_vector(lat, lon);
    s.sin_mask = std::sin(min_el);
    s.sin2_mask = s.sin_mask * s.sin_mask;
    return s;
}

void gmst_rotation_matrix(double t_sec, double matrix[9]) {
    // Days since J2000 (t_sec in seconds)
    const double d = t_sec / SECONDS_PER_DAY;
    // Greenwich Mean Sidereal Time
    double theta_deg = GMST_J2000_DEGREES + GMST_DEGREES_PER_DAY * d;
    theta_deg = std::fmod(theta_deg, DEGREES_PER_REVOLUTION);
    if (theta_deg < 0.0) theta_deg += DEGREES_PER_REVOLUTION;
    const double theta_rad = theta_deg * DEGREES_TO_RADIANS;

    const double c = std::cos(theta_rad);
    const double s = std::sin(theta_rad);

    // Rz(theta)
    matrix[0] =  c; matrix[1] =  s; matrix[2] = 0.0;
    matrix[3] = -s; matrix[4] =  c; matrix[5] = 0.0;
    matrix[6] = 0.0; matrix[7] = 0.0; matrix[8] = 1.0;
}

Vec3 rotate_vector(const double matrix[9], const Vec3& v) {
    return {
        matrix[0] * v.x + matrix[1] * v.y + matrix[2] * v.z,
        matrix[3] * v.x + matrix[4] * v.y + matrix[5] * v.z,
        matrix[6] * v.x + matrix[7] * v.y + matrix[8] * v.z
    };
}

double elevation_angle(const Vec3& sat_ecef, const Vec3& stn_ecef, const Vec3& stn_up) {
    const Vec3 d = sat_ecef.sub(stn_ecef);
    const double dist = d.norm();
    if (dist <= 0.0) return NAN;
    double sin_el = d.dot(stn_up) / dist;
    if (sin_el > 1.0) sin_el = 1.0;
    if (sin_el < -1.0) sin_el = -1.0;
    return std::asin(sin_el);
}

double sin_elevation(const Vec3& sat_ecef, const Vec3& stn_ecef, const Vec3& stn_up) {
    const Vec3 d = sat_ecef.sub(stn_ecef);
    const double dist = d.norm();
    if (dist <= 0.0) return NAN;
    return d.dot(stn_up) / dist;
}

bool elevation_check_fast(const Vec3& sat_ecef, const StationData& stn) {
    const Vec3 d = sat_ecef.sub(stn.ecef_pos);
    const double d2 = d.norm_sq();
    if (d2 <= 0.0) return false;

    const double x = d.dot(stn.up_vec);
    const double x2 = x * x;
    const double rhs = stn.sin2_mask * d2;

    if (stn.sin_mask >= 0.0) {
        return (x >= 0.0) && (x2 >= rhs);
    } else {
        return (x >= 0.0) || (x2 <= rhs);
    }
}

bool elevation_check_fast(const Vec3& sat_ecef, const Vec3& stn_ecef, const Vec3& stn_up, double min_el) {
    const Vec3 d = sat_ecef.sub(stn_ecef);
    const double d2 = d.norm_sq();
    if (d2 <= 0.0) return false;

    const double x = d.dot(stn_up);
    const double x2 = x * x;
    const double sin_mask = std::sin(min_el);
    const double rhs = (sin_mask * sin_mask) * d2;

    if (sin_mask >= 0.0) {
        return (x >= 0.0) && (x2 >= rhs);
    } else {
        return (x >= 0.0) || (x2 <= rhs);
    }
}

} // namespace vyoma::lowering
