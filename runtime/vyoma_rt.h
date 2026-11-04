#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Print runtime functions
void vy_print_i64(int64_t v);
void vy_print_f64(double v);
void vy_print_bool(int32_t v);
void vy_print_str(const char* s, int64_t len);
void vy_print_newline(void);

// Time and Epoch conversion
double vy_epoch_parse(const char* iso8601);

// Error and Bounds check failure
void vy_bounds_check_fail(int64_t index, int64_t size, int32_t line, int32_t col);

// Orbital propagation and solver utilities
double vy_kepler_solve(double M, double e);

// Collection loaders and constellation generators
int64_t vy_walker_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                        double altitude, double inclination, double* out_buffer);
int64_t vy_walk_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                      double altitude, double inclination, double* out_buffer);

int64_t vy_load_tle(const char* path, double* out_buffer);
int64_t vy_load_ground_stations(const char* path, double* out_buffer);

#ifdef __cplusplus
}
#endif
