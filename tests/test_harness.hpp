#pragma once

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

#define VAIL_CHECK(cond)                                                                 \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            throw std::runtime_error(std::string("Check failed: ") + #cond +             \
                                     " at " + __FILE__ + ":" + std::to_string(__LINE__));\
        }                                                                                \
    } while (0)

#define VAIL_CHECK_NEAR(val, expected, tol)                                              \
    do {                                                                                 \
        const double _v = static_cast<double>(val);                                      \
        const double _e = static_cast<double>(expected);                                 \
        const double _t = static_cast<double>(tol);                                      \
        if (std::abs(_v - _e) > _t) {                                                    \
            throw std::runtime_error(std::string("Near check failed: |") + #val + " (" + \
                                     std::to_string(_v) + ") - " + #expected + " (" +    \
                                     std::to_string(_e) + ")| > " + std::to_string(_t) + \
                                     " at " + __FILE__ + ":" + std::to_string(__LINE__));\
        }                                                                                \
    } while (0)

namespace vail::tests {
void run_powerflow_tests();
void run_ieee_case_tests();
void run_shortcircuit_tests();
void run_gpu_compute_tests();
void run_protection_and_io_tests();
void run_coordination_tests();
void run_study_file_tests();
void run_edit_tests();
void run_coupling_tests();
void run_case_tests();
void run_study_tests();
void run_pair_tests();
void run_transformer_tests();
void run_open_conductor_tests();
void run_sparse_tests();
void run_exchange_tests();
void run_compare_tests();
void run_merge_tests();
void run_history_tests();
void run_issued_tests();
void run_gzip_tests();
void run_model_file_tests(const char* program);
int save_over_and_over(const char* path, const char* name);
} // namespace vail::tests
