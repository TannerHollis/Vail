#include "test_harness.hpp"

#include <vail/compute/sparse_solver.hpp>

#include <algorithm>
#include <random>
#include <type_traits>

/// The sparse solver against plain Gaussian elimination on full matrices.
namespace vail::tests {

namespace {

template <typename Scalar>
using Dense = std::vector<std::vector<Scalar>>;

template <typename Scalar>
std::vector<Scalar> eliminate(Dense<Scalar> a, std::vector<Scalar> b) {
    const std::size_t n = b.size();
    for (std::size_t k = 0; k < n; ++k) {
        std::size_t best = k;
        for (std::size_t i = k + 1; i < n; ++i) {
            if (std::abs(a[i][k]) > std::abs(a[best][k])) best = i;
        }
        std::swap(a[k], a[best]);
        std::swap(b[k], b[best]);
        for (std::size_t i = k + 1; i < n; ++i) {
            const Scalar f = a[i][k] / a[k][k];
            for (std::size_t j = k; j < n; ++j) a[i][j] -= f * a[k][j];
            b[i] -= f * b[k];
        }
    }
    for (std::size_t k = n; k-- > 0;) {
        for (std::size_t j = k + 1; j < n; ++j) b[k] -= a[k][j] * b[j];
        b[k] /= a[k][k];
    }
    return b;
}

template <typename Scalar>
struct Random {
    std::mt19937 engine{7};
    std::uniform_real_distribution<Real> number{-1.0, 1.0};

    Scalar operator()() {
        const Real re = number(engine);
        if constexpr (std::is_same_v<Scalar, Real>) return re;
        else return {re, number(engine)};
    }
    std::size_t below(std::size_t n) { return std::uniform_int_distribution<std::size_t>(0, n - 1)(engine); }
};

template <typename Scalar>
compute::SparseMatrixCSR<Scalar> compress(const Dense<Scalar>& a) {
    compute::SparseMatrixBuilder<Scalar> builder(a.size(), a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t j = 0; j < a.size(); ++j) {
            if (a[i][j] != Scalar{0}) builder.add(i, j, a[i][j]);
        }
    }
    return builder.build();
}

template <typename Scalar>
void compare(const Dense<Scalar>& a, Random<Scalar>& random) {
    const std::size_t n = a.size();
    const auto matrix = compress(a);
    std::vector<Scalar> b(n);
    for (auto& v : b) v = random();

    const auto product = matrix.multiply(b);
    for (std::size_t i = 0; i < n; ++i) {
        Scalar sum{0};
        for (std::size_t j = 0; j < n; ++j) sum += a[i][j] * b[j];
        VAIL_CHECK_NEAR(std::abs(product[i] - sum), 0.0, 1e-12);
    }

    compute::SparseLUSolver<Scalar> solver;
    VAIL_CHECK(solver.factorize(matrix));
    const auto close = [n](const std::vector<Scalar>& got, const std::vector<Scalar>& expected) {
        Real size = 1.0;
        for (const auto& v : expected) size = std::max(size, std::abs(v));
        for (std::size_t i = 0; i < n; ++i) VAIL_CHECK_NEAR(std::abs(got[i] - expected[i]) / size, 0.0, 1e-8);
    };
    close(solver.solve(b), eliminate(a, b));

    const std::vector<std::size_t> columns{0, n / 2, n - 1};
    const auto inverse = solver.solve_unit_columns(columns);
    for (std::size_t c = 0; c < columns.size(); ++c) {
        std::vector<Scalar> unit(n, Scalar{0});
        unit[columns[c]] = Scalar{1};
        close(inverse[c], eliminate(a, unit));
    }
}

template <typename Scalar>
void run_for() {
    Random<Scalar> random;
    for (const std::size_t n : {1, 2, 5, 20, 60}) {
        for (int trial = 0; trial < 10; ++trial) {
            // Like a network: a tree with a few loops, and a little from each bus to ground
            Dense<Scalar> a(n, std::vector<Scalar>(n, Scalar{0}));
            const auto join = [&](std::size_t i, std::size_t j) {
                if (i == j) return;
                const Scalar y = random() + Scalar{1.5};
                a[i][j] -= y;
                a[j][i] -= y;
                a[i][i] += y;
                a[j][j] += y;
            };
            for (std::size_t i = 1; i < n; ++i) join(i, random.below(i));
            for (std::size_t i = 0; i < n / 3; ++i) join(random.below(n), random.below(n));
            for (std::size_t i = 0; i < n; ++i) a[i][i] += Scalar{0.1};
            compare(a, random);

            // Nothing on the diagonal, so that the solver has to take other rows
            if (n < 2) continue;
            Dense<Scalar> b(n, std::vector<Scalar>(n, Scalar{0}));
            for (std::size_t i = 0; i < n; ++i) {
                b[i][(i + 1) % n] = random() + Scalar{3};
                const std::size_t j = random.below(n);
                if (j != i && j != (i + 1) % n) b[i][j] = random();
            }
            compare(b, random);
        }
    }

    // Two equal rows, an empty row, and a part that nothing ties to ground have no solution.
    const Scalar o{0}, one{1}, two{2}, four{4};
    compute::SparseLUSolver<Scalar> solver;
    VAIL_CHECK(!solver.factorize(compress(Dense<Scalar>{{one, two}, {one, two}})));
    VAIL_CHECK(!solver.factorize(compress(Dense<Scalar>{{one, o}, {o, o}})));
    VAIL_CHECK(!solver.factorize(compress(Dense<Scalar>{{one, -one, o}, {-one, one, o}, {o, o, one}})));
    VAIL_CHECK(!solver.is_factorized());
    // The solver still works after that.
    VAIL_CHECK(solver.factorize(compress(Dense<Scalar>{{o, two}, {four, o}})));
    const auto x = solver.solve({two, four});
    VAIL_CHECK_NEAR(std::abs(x[0] - one), 0.0, 1e-14);
    VAIL_CHECK_NEAR(std::abs(x[1] - one), 0.0, 1e-14);
}

} // namespace

void run_sparse_tests() {
    run_for<Real>();
    run_for<Complex>();

    // Values at the same place add up, and one that is set replaces them.
    compute::SparseMatrixBuilder<Real> builder(2, 2);
    builder.add(0, 1, 1.5);
    builder.add(0, 1, 2.0);
    builder.add(1, 0, 9.0);
    builder.set(1, 0, 4.0);
    const auto m = builder.build();
    VAIL_CHECK(m.nnz() == 2 && m.get(0, 1) == 3.5 && m.get(1, 0) == 4.0 && m.get(0, 0) == 0.0);
}

} // namespace vail::tests
