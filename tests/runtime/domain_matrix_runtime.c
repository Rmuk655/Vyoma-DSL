#include "vyoma_rt.h"

#include <math.h>
#include <stdio.h>

static int expect_close(const char* name, double actual, double expected) {
    if (fabs(actual - expected) < 1e-10) return 1;
    fprintf(stderr, "%s: expected %.12g, got %.12g\n", name, expected, actual);
    return 0;
}

int main(void) {
    int passed = 1;
    const double matrix[] = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0};
    double transposed[6];
    vy_matrix_transpose(matrix, transposed, 2, 3);
    passed &= expect_close("transpose[0]", transposed[0], 1.0);
    passed &= expect_close("transpose[1]", transposed[1], 4.0);
    passed &= expect_close("transpose[2]", transposed[2], 2.0);
    passed &= expect_close("transpose[5]", transposed[5], 6.0);

    const double lhs[] = {1.0, 2.0, 3.0, 4.0};
    const double rhs[] = {5.0, 6.0, 7.0, 8.0};
    double product[4];
    vy_matrix_multiply(lhs, rhs, product, 2, 2, 2, 2);
    passed &= expect_close("multiply[0]", product[0], 19.0);
    passed &= expect_close("multiply[3]", product[3], 50.0);

    const double pivoted[] = {0.0, 1.0, 1.0, 0.0};
    passed &= expect_close("determinant", vy_matrix_determinant(pivoted, 2, 2), -1.0);

    const double invertible[] = {4.0, 7.0, 2.0, 6.0};
    double inverse[4];
    vy_matrix_inverse(invertible, inverse, 2, 2);
    passed &= expect_close("inverse[0]", inverse[0], 0.6);
    passed &= expect_close("inverse[1]", inverse[1], -0.7);
    passed &= expect_close("inverse[2]", inverse[2], -0.2);
    passed &= expect_close("inverse[3]", inverse[3], 0.4);

    const double matrix3[] = {1.0, 0.0, 0.0,
                              0.0, 2.0, 0.0,
                              0.0, 0.0, 3.0};
    const double vector[] = {2.0, 3.0, 4.0};
    double vectorResult[3];
    vy_matrix_vector_multiply(matrix3, vector, vectorResult, 3, 3);
    passed &= expect_close("matrix-vector[0]", vectorResult[0], 2.0);
    passed &= expect_close("matrix-vector[1]", vectorResult[1], 6.0);
    passed &= expect_close("matrix-vector[2]", vectorResult[2], 12.0);

    passed &= vy_orbit_propagate_count(0.0, 20.0, 10.0, 7000000.0, 0.01) == 3;
    passed &= vy_orbit_propagate_count(0.0, 19.0, 10.0, 7000000.0, 0.01) == 2;
    return passed ? 0 : 1;
}
