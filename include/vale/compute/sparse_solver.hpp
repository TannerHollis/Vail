#pragma once

#include <vale/core/network.hpp>
#include <vale/core/types.hpp>

#include <complex>
#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace vale::compute {

/// Compressed Sparse Row (CSR) matrix for Real or Complex scalars.
template <typename Scalar>
struct SparseMatrixCSR {
    std::size_t rows{0};
    std::size_t cols{0};
    std::vector<int> row_ptr;
    std::vector<int> col_idx;
    std::vector<Scalar> values;

    SparseMatrixCSR() = default;
    SparseMatrixCSR(std::size_t r, std::size_t c) : rows(r), cols(c), row_ptr(r + 1, 0) {}

    [[nodiscard]] std::size_t nnz() const noexcept { return values.size(); }

    /// Multiply CSR matrix by dense vector y = A * x
    [[nodiscard]] std::vector<Scalar> multiply(const std::vector<Scalar>& x) const {
        std::vector<Scalar> y(rows, Scalar{0});
        for (std::size_t i = 0; i < rows; ++i) {
            Scalar sum{0};
            for (int k = row_ptr[i]; k < row_ptr[i + 1]; ++k) {
                sum += values[static_cast<std::size_t>(k)] * x[static_cast<std::size_t>(col_idx[static_cast<std::size_t>(k)])];
            }
            y[i] = sum;
        }
        return y;
    }

    [[nodiscard]] Scalar get(std::size_t r, std::size_t c) const noexcept {
        for (int k = row_ptr[r]; k < row_ptr[r + 1]; ++k) {
            const auto col = static_cast<std::size_t>(col_idx[static_cast<std::size_t>(k)]);
            if (col == c) return values[static_cast<std::size_t>(k)];
            if (col > c) break;
        }
        return Scalar{0};
    }
};

/// Fast triplet / map accumulator that compresses into CSR format.
template <typename Scalar>
class SparseMatrixBuilder {
public:
    SparseMatrixBuilder(std::size_t rows, std::size_t cols)
        : rows_(rows), cols_(cols), row_maps_(rows) {}

    void add(std::size_t r, std::size_t c, Scalar val) {
        if (r >= rows_ || c >= cols_) return;
        if (std::abs(val) == 0.0) return;
        row_maps_[r][static_cast<int>(c)] += val;
    }

    void set(std::size_t r, std::size_t c, Scalar val) {
        if (r >= rows_ || c >= cols_) return;
        row_maps_[r][static_cast<int>(c)] = val;
    }

    [[nodiscard]] SparseMatrixCSR<Scalar> build() const {
        SparseMatrixCSR<Scalar> csr(rows_, cols_);
        std::size_t total_nnz = 0;
        for (const auto& rm : row_maps_) total_nnz += rm.size();

        csr.col_idx.reserve(total_nnz);
        csr.values.reserve(total_nnz);

        int running = 0;
        for (std::size_t i = 0; i < rows_; ++i) {
            csr.row_ptr[i] = running;
            for (const auto& [col, val] : row_maps_[i]) {
                csr.col_idx.push_back(col);
                csr.values.push_back(val);
                ++running;
            }
        }
        csr.row_ptr[rows_] = running;
        return csr;
    }

private:
    std::size_t rows_{0};
    std::size_t cols_{0};
    std::vector<std::map<int, Scalar>> row_maps_;
};

/// Sparse direct LU solver. Columns are taken in minimum-degree order to keep the factors sparse, and each one costs
/// only as much as the non-zeros it touches, so networks of many thousands of buses solve quickly.
template <typename Scalar>
class SparseLUSolver {
public:
    SparseLUSolver() = default;

    /// Factorize P * A * Q = L * U. Returns true if non-singular.
    bool factorize(const SparseMatrixCSR<Scalar>& matrix, Real pivot_tol = 1e-12);

    /// Solve A * x = b for a single right-hand side vector.
    [[nodiscard]] std::vector<Scalar> solve(const std::vector<Scalar>& rhs) const;

    /// Solve A * X = I_cols for a subset of unit column vectors (computes columns of Z_bus = Y_bus^-1 in parallel).
    [[nodiscard]] std::vector<std::vector<Scalar>> solve_unit_columns(
        const std::vector<std::size_t>& col_indices,
        unsigned int num_threads = 0) const;

    [[nodiscard]] bool is_factorized() const noexcept { return factorized_; }
    [[nodiscard]] std::size_t dim() const noexcept { return n_; }

private:
    std::size_t n_{0};
    bool factorized_{false};
    /// One triangular factor, stored by column without its diagonal.
    struct Factor {
        std::vector<std::size_t> start{0};
        std::vector<std::size_t> row;
        std::vector<Scalar> value;
    };
    std::vector<std::size_t> row_position_;  // position of each original row
    std::vector<std::size_t> column_at_;     // original column at each position
    Factor lower_; // unit diagonal
    Factor upper_;
    std::vector<Scalar> u_diag_;
};

/// Builds Positive (Y1), Negative (Y2), and Zero-Sequence (Y0) nodal admittance matrices,
/// including exact zero-sequence mutual coupling inversion, 2W/3W transformers, generators, and shunts.
class NetworkAdmittanceBuilder {
public:
    /// Build positive-sequence Y_bus for Power Flow (excludes generator internal reactances and motor shunts).
    [[nodiscard]] static SparseMatrixCSR<Complex> build_powerflow_ybus(
        const NetworkModel& net,
        bool include_phase_shifters = true);

    /// Build sequence admittance matrix Y_seq (seq = 0, 1, or 2) for Short-Circuit analysis.
    /// Includes subtransient/sequence generator admittances, mutually coupled zero-sequence lines,
    /// 2W/3W transformers, shunts, and optional pre-fault load admittances.
    [[nodiscard]] static SparseMatrixCSR<Complex> build_shortcircuit_ybus(
        const NetworkModel& net,
        int seq,
        bool include_phase_shifts = false,
        int exclude_line_id = -1);

    /// Compute the 2m x 2m coupled zero-sequence branch admittance matrix Y_branch = Z_branch^-1
    /// for a connected component of mutually coupled lines.
    static void stamp_zero_sequence_lines_with_mutuals(
        const NetworkModel& net,
        SparseMatrixBuilder<Complex>& builder,
        int exclude_line_id = -1);
};

} // namespace vale::compute
