#include "test_harness.hpp"

#include <iostream>

int main() {
    try {
        std::cout << "Running Power Flow unit tests...\n";
        vail::tests::run_powerflow_tests();

        std::cout << "Running Short-Circuit & Mutual Coupling unit tests...\n";
        vail::tests::run_shortcircuit_tests();

        std::cout << "Running GPU / Multi-Core CPU Compute Parity unit tests...\n";
        vail::tests::run_gpu_compute_tests();

        std::cout << "Running Phase 2 & Phase 3 Protection, Stepped-Event, Breaker Duty, I/O & C ABI unit tests...\n";
        vail::tests::run_protection_and_io_tests();

        std::cout << "Running coordination tests...\n";
        vail::tests::run_coordination_tests();

        std::cout << "Running study file tests...\n";
        vail::tests::run_study_file_tests();

        std::cout << "Running editing tests...\n";
        vail::tests::run_edit_tests();

        std::cout << "Running case tests...\n";
        vail::tests::run_case_tests();

        std::cout << "Running study tests...\n";
        vail::tests::run_study_tests();
        vail::tests::run_pair_tests();
        vail::tests::run_transformer_tests();
        std::cout << "Running open conductor tests...\n";
        vail::tests::run_open_conductor_tests();
        std::cout << "Running sparse solver tests...\n";
        vail::tests::run_sparse_tests();
        std::cout << "Running exchange format tests...\n";
        vail::tests::run_exchange_tests();
        std::cout << "Running comparison tests...\n";
        vail::tests::run_compare_tests();

        std::cout << "All tests passed.\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "TEST FAILURE: " << ex.what() << "\n";
        return 1;
    }
}
