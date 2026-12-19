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

// Bounds check failure, orbit row count and matrix helpers
void vy_bounds_check_fail(int64_t index, int64_t size, int32_t line, int32_t col);
int32_t vy_str_eq(const char* a, int64_t a_len, const char* b, int64_t b_len);
void vy_div_zero(int32_t line, int32_t col);
void vy_array_size_fail(int64_t size, int32_t line, int32_t col);
void vy_zero_vector_fail(int32_t line, int32_t col);
void vy_step_fail(int32_t line, int32_t col);
void vy_eccentricity_fail(int32_t line, int32_t col);
void vy_frame_matrix(double t, double* out);
void vy_eop_set_path(const char* path);
void vy_ground_angle_check(int64_t field, double radians, int32_t line, int32_t col);
void vy_int_overflow_fail(int32_t line, int32_t col);
double vy_label_intern(const char* p, int64_t len);
const char* vy_label_ptr(double id);
int64_t vy_label_len(double id);
void vy_timegrid_order_fail(int32_t line, int32_t col);
int64_t vy_orbit_propagate_count(double start, double duration, double step,
                                 double semi_major_axis, double eccentricity);
void vy_matrix_dimension_fail(int64_t expected, int64_t actual);
void vy_matrix_transpose(const double* input, double* output,
                         int64_t rows, int64_t columns);
void vy_matrix_multiply(const double* lhs, const double* rhs, double* output,
                        int64_t lhs_rows, int64_t lhs_columns,
                        int64_t rhs_rows, int64_t rhs_columns);
void vy_matrix_vector_multiply(const double* matrix, const double* vector,
                               double* output, int64_t rows, int64_t columns);
double vy_matrix_determinant(const double* matrix, int64_t rows, int64_t columns);
void vy_matrix_inverse(const double* matrix, double* output,
                       int64_t rows, int64_t columns);

// Orbital propagation and solver utilities
double vy_kepler_solve(double M, double e);
int32_t vy_cartesian_state_is_valid(double rx, double ry, double rz,
                                    double vx, double vy, double vz);
void vy_cartesian_state_check(double rx, double ry, double rz,
                              double vx, double vy, double vz);

// Collection loaders and constellation generators
int64_t vy_walker_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                        double altitude, double inclination, double* out_buffer);
int64_t vy_walker_delta_dsl(int64_t num_sats, int64_t num_planes,
                            double altitude, double inclination, double* out_buffer);
int64_t vy_walk_delta(int32_t num_sats, int32_t num_planes, int32_t f_phasing,
                      double altitude, double inclination, double* out_buffer);

int64_t vy_load_tle(const char* path, double* out_buffer);
int64_t vy_load_ground_stations(const char* path, double* out_buffer);
int64_t vy_load_tle_bounded(const char* path, double* out_buffer, int64_t capacity);
int64_t vy_load_ground_stations_bounded(const char* path, double* out_buffer,
                                        int64_t capacity);

#ifdef __cplusplus
}
#endif
