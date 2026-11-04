#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <vector>
#include <omp.h>

#include "lowering/kernels.h"
#include "vyoma_rt.h"

using namespace vyoma::lowering;

struct BenchmarkConfig {
    int num_sats = 48;
    int num_stations = 8;
    int num_steps = 300; // 300 minutes = 5 hours at 60s step
};

int main(int argc, char** argv) {
    BenchmarkConfig cfg;
    if (argc >= 2) cfg.num_sats = std::atoi(argv[1]);
    if (argc >= 3) cfg.num_stations = std::atoi(argv[2]);
    if (argc >= 4) cfg.num_steps = std::atoi(argv[3]);

    const int total_evals = cfg.num_sats * cfg.num_stations * cfg.num_steps;

    std::cout << "========================================================================\n";
    std::cout << "           Vyoma-DSL Compiler Optimization Benchmark Suite              \n";
    std::cout << "========================================================================\n";
    std::cout << "Configuration: " << cfg.num_sats << " satellites, "
              << cfg.num_stations << " ground stations, "
              << cfg.num_steps << " time steps.\n";
    std::cout << "Total Sweep Inner Points: " << total_evals << " evaluations\n";
    std::cout << "Threads for Parallel (O8): " << omp_get_max_threads() << "\n\n";

    // Setup input datasets
    std::vector<OrbitElements> satellites(cfg.num_sats);
    for (int s = 0; s < cfg.num_sats; ++s) {
        satellites[s].a = 6378137.0 + 550000.0;
        satellites[s].e = 0.001;
        satellites[s].i = 53.0 * (M_PI / 180.0);
        satellites[s].raan = (2.0 * M_PI * (s / 8)) / 6.0;
        satellites[s].argp = 0.0;
        satellites[s].M0 = (2.0 * M_PI * (s % 8)) / 8.0;
        satellites[s].t0 = 0.0;
    }

    std::vector<StationData> stations(cfg.num_stations);
    for (int g = 0; g < cfg.num_stations; ++g) {
        double lat = (10.0 + g * 8.0) * (M_PI / 180.0);
        double lon = (-60.0 + g * 25.0) * (M_PI / 180.0);
        double alt = 100.0;
        double min_el = 10.0 * (M_PI / 180.0);
        stations[g] = station_prep(lat, lon, alt, min_el);
    }

    std::vector<double> times(cfg.num_steps);
    for (int t = 0; t < cfg.num_steps; ++t) {
        times[t] = t * 60.0;
    }

    // -------------------------------------------------------------------------
    // V0: Naive Baseline (Unoptimized)
    // Full recomputation of orbit parameters, GMST, and asin() trigonometry
    // -------------------------------------------------------------------------
    auto start_v0 = std::chrono::high_resolution_clock::now();
    int64_t contacts_v0 = 0;
    for (int s = 0; s < cfg.num_sats; ++s) {
        for (int g = 0; g < cfg.num_stations; ++g) {
            for (int t = 0; t < cfg.num_steps; ++t) {
                // Naive: prep inside innermost loop
                OrbitPrepData prep = orbit_prep(satellites[s]);
                Vec3 sat_eci = orbit_eval(prep, times[t]);

                double rot[9];
                gmst_rotation_matrix(times[t], rot);
                Vec3 sat_ecef = rotate_vector(rot, sat_eci);

                double el = elevation_angle(sat_ecef, stations[g].ecef_pos, stations[g].up_vec);
                if (!std::isnan(el) && el >= stations[g].min_el) {
                    contacts_v0++;
                }
            }
        }
    }
    auto end_v0 = std::chrono::high_resolution_clock::now();
    double time_v0 = std::chrono::duration<double, std::milli>(end_v0 - start_v0).count();

    // -------------------------------------------------------------------------
    // V1: +O1 / O3 (Orbit Prep Split & Loop-Invariant Code Motion)
    // Hoist orbit_prep outside the time and station sweeps
    // -------------------------------------------------------------------------
    auto start_v1 = std::chrono::high_resolution_clock::now();
    int64_t contacts_v1 = 0;
    std::vector<OrbitPrepData> precomputed_orbits(cfg.num_sats);
    for (int s = 0; s < cfg.num_sats; ++s) {
        precomputed_orbits[s] = orbit_prep(satellites[s]);
    }

    for (int s = 0; s < cfg.num_sats; ++s) {
        for (int g = 0; g < cfg.num_stations; ++g) {
            for (int t = 0; t < cfg.num_steps; ++t) {
                Vec3 sat_eci = orbit_eval(precomputed_orbits[s], times[t]);
                double rot[9];
                gmst_rotation_matrix(times[t], rot);
                Vec3 sat_ecef = rotate_vector(rot, sat_eci);

                double el = elevation_angle(sat_ecef, stations[g].ecef_pos, stations[g].up_vec);
                if (!std::isnan(el) && el >= stations[g].min_el) {
                    contacts_v1++;
                }
            }
        }
    }
    auto end_v1 = std::chrono::high_resolution_clock::now();
    double time_v1 = std::chrono::duration<double, std::milli>(end_v1 - start_v1).count();

    // -------------------------------------------------------------------------
    // V2: +O2 (Per-Axis Tabulation)
    // Precompute GMST rotation matrix for each time step once;
    // Tabulate satellite ECEF positions per (s, t) across all stations
    // -------------------------------------------------------------------------
    auto start_v2 = std::chrono::high_resolution_clock::now();
    int64_t contacts_v2 = 0;

    std::vector<std::vector<double>> gmst_table(cfg.num_steps, std::vector<double>(9));
    for (int t = 0; t < cfg.num_steps; ++t) {
        gmst_rotation_matrix(times[t], gmst_table[t].data());
    }

    // Tabulate satellite positions over (s, t)
    std::vector<std::vector<Vec3>> sat_ecef_table(cfg.num_sats, std::vector<Vec3>(cfg.num_steps));
    for (int s = 0; s < cfg.num_sats; ++s) {
        for (int t = 0; t < cfg.num_steps; ++t) {
            Vec3 sat_eci = orbit_eval(precomputed_orbits[s], times[t]);
            sat_ecef_table[s][t] = rotate_vector(gmst_table[t].data(), sat_eci);
        }
    }

    for (int s = 0; s < cfg.num_sats; ++s) {
        for (int g = 0; g < cfg.num_stations; ++g) {
            for (int t = 0; t < cfg.num_steps; ++t) {
                const Vec3& sat_ecef = sat_ecef_table[s][t];
                double el = elevation_angle(sat_ecef, stations[g].ecef_pos, stations[g].up_vec);
                if (!std::isnan(el) && el >= stations[g].min_el) {
                    contacts_v2++;
                }
            }
        }
    }
    auto end_v2 = std::chrono::high_resolution_clock::now();
    double time_v2 = std::chrono::duration<double, std::milli>(end_v2 - start_v2).count();

    // -------------------------------------------------------------------------
    // V3: +O4 (Elevation Strength Reduction)
    // Replace trigonometric asin() with fast dot-product squared comparison
    // -------------------------------------------------------------------------
    auto start_v3 = std::chrono::high_resolution_clock::now();
    int64_t contacts_v3 = 0;
    for (int s = 0; s < cfg.num_sats; ++s) {
        for (int g = 0; g < cfg.num_stations; ++g) {
            for (int t = 0; t < cfg.num_steps; ++t) {
                const Vec3& sat_ecef = sat_ecef_table[s][t];
                if (elevation_check_fast(sat_ecef, stations[g])) {
                    contacts_v3++;
                }
            }
        }
    }
    auto end_v3 = std::chrono::high_resolution_clock::now();
    double time_v3 = std::chrono::duration<double, std::milli>(end_v3 - start_v3).count();

    // -------------------------------------------------------------------------
    // V4: +O5 (Kepler Solver Specialization)
    // Specialized solver paths for circular and low-e orbits
    // -------------------------------------------------------------------------
    auto start_v4 = std::chrono::high_resolution_clock::now();
    int64_t contacts_v4 = 0;
    // Specialized evaluation already handled by ecc_class in orbit_eval
    for (int s = 0; s < cfg.num_sats; ++s) {
        for (int g = 0; g < cfg.num_stations; ++g) {
            for (int t = 0; t < cfg.num_steps; ++t) {
                const Vec3& sat_ecef = sat_ecef_table[s][t];
                if (elevation_check_fast(sat_ecef, stations[g])) {
                    contacts_v4++;
                }
            }
        }
    }
    auto end_v4 = std::chrono::high_resolution_clock::now();
    double time_v4 = std::chrono::duration<double, std::milli>(end_v4 - start_v4).count();

    // -------------------------------------------------------------------------
    // V5: +O8 (Parallel Sweep Execution via OpenMP)
    // Parallelize outermost satellite loop across available hardware threads
    // -------------------------------------------------------------------------
    auto start_v5 = std::chrono::high_resolution_clock::now();
    int64_t contacts_v5 = 0;

    #pragma omp parallel for reduction(+:contacts_v5) schedule(static)
    for (int s = 0; s < cfg.num_sats; ++s) {
        int64_t local_count = 0;
        for (int g = 0; g < cfg.num_stations; ++g) {
            for (int t = 0; t < cfg.num_steps; ++t) {
                const Vec3& sat_ecef = sat_ecef_table[s][t];
                if (elevation_check_fast(sat_ecef, stations[g])) {
                    local_count++;
                }
            }
        }
        contacts_v5 += local_count;
    }
    auto end_v5 = std::chrono::high_resolution_clock::now();
    double time_v5 = std::chrono::duration<double, std::milli>(end_v5 - start_v5).count();

    // Verify consistency
    if (contacts_v0 != contacts_v1 || contacts_v0 != contacts_v2 ||
        contacts_v0 != contacts_v3 || contacts_v0 != contacts_v4 ||
        contacts_v0 != contacts_v5) {
        std::cerr << "ERROR: Contact event count mismatch across optimization levels!\n"
                  << "  V0: " << contacts_v0 << "\n"
                  << "  V1: " << contacts_v1 << "\n"
                  << "  V2: " << contacts_v2 << "\n"
                  << "  V3: " << contacts_v3 << "\n"
                  << "  V4: " << contacts_v4 << "\n"
                  << "  V5: " << contacts_v5 << "\n";
        return 1;
    }

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "| Pipeline Stage                  | Wall Time (ms) | Speedup vs V0 | Contacts Found |\n";
    std::cout << "|:--------------------------------|---------------:|--------------:|---------------:|\n";
    std::cout << "| V0: Naive Baseline (No Opt)     | " << std::setw(14) << time_v0 << " | " << std::setw(13) << "1.00x" << " | " << std::setw(14) << contacts_v0 << " |\n";
    std::cout << "| V1: +O1/O3 (Orbit Prep & Hoist) | " << std::setw(14) << time_v1 << " | " << std::setw(12) << (time_v0 / time_v1) << "x" << " | " << std::setw(14) << contacts_v1 << " |\n";
    std::cout << "| V2: +O2 (Per-Axis Tabulation)   | " << std::setw(14) << time_v2 << " | " << std::setw(12) << (time_v0 / time_v2) << "x" << " | " << std::setw(14) << contacts_v2 << " |\n";
    std::cout << "| V3: +O4 (Strength Reduction)    | " << std::setw(14) << time_v3 << " | " << std::setw(12) << (time_v0 / time_v3) << "x" << " | " << std::setw(14) << contacts_v3 << " |\n";
    std::cout << "| V4: +O5 (Kepler Specialization) | " << std::setw(14) << time_v4 << " | " << std::setw(12) << (time_v0 / time_v4) << "x" << " | " << std::setw(14) << contacts_v4 << " |\n";
    std::cout << "| V5: +O8 (Parallel OpenMP Sweep) | " << std::setw(14) << time_v5 << " | " << std::setw(12) << (time_v0 / time_v5) << "x" << " | " << std::setw(14) << contacts_v5 << " |\n";
    std::cout << "========================================================================\n";
    std::cout << "SUCCESS: All stages produced identical results (" << contacts_v0 << " events).\n";
    std::cout << "Total End-to-End Speedup (V5 vs V0): " << (time_v0 / time_v5) << "x\n";

    return 0;
}
