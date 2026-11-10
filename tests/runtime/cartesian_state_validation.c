#include "vyoma_rt.h"

#include <math.h>
#include <stdio.h>

static int expect_valid(const char* name, double rx, double ry, double rz,
                        double vx, double vy, double vz, int expected) {
    int actual = vy_cartesian_state_is_valid(rx, ry, rz, vx, vy, vz);
    if (actual == expected) return 0;
    fprintf(stderr, "CartesianState validation mismatch: %s\n", name);
    return 1;
}

int main(void) {
    const double radius = 7000000.0;
    const double mu = 3.986004418e14;
    const double circular_speed = sqrt(mu / radius);

    if (expect_valid("circular equatorial", radius, 0.0, 0.0,
                     0.0, circular_speed, 0.0, 1)) return 1;
    if (expect_valid("circular inclined", radius, 0.0, 0.0,
                     0.0, circular_speed * 0.8, circular_speed * 0.6, 1)) return 1;
    if (expect_valid("eccentric equatorial", radius, 0.0, 0.0,
                     0.0, 7500.0, 0.0, 1)) return 1;
    if (expect_valid("zero position", 0.0, 0.0, 0.0,
                     0.0, circular_speed, 0.0, 0)) return 1;
    if (expect_valid("radial state", radius, 0.0, 0.0,
                     7500.0, 0.0, 0.0, 0)) return 1;
    if (expect_valid("unbound state", radius, 0.0, 0.0,
                     0.0, 12000.0, 0.0, 0)) return 1;
    if (expect_valid("non-finite position", INFINITY, 0.0, 0.0,
                     0.0, circular_speed, 0.0, 0)) return 1;
    if (expect_valid("non-finite velocity", radius, 0.0, 0.0,
                     0.0, NAN, 0.0, 0)) return 1;
    return 0;
}
