#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <string>

namespace vale {

using Real = double;
using Complex = std::complex<double>;

inline constexpr Real kPi = std::numbers::pi_v<Real>;
inline constexpr Real kDegToRad = kPi / 180.0;
inline constexpr Real kRadToDeg = 180.0 / kPi;
inline constexpr Real kSqrt3 = 1.7320508075688772935274463415059;
inline constexpr Real kInvSqrt3 = 1.0 / kSqrt3;

/// Fortescue operator a = 1.0 angle(120 deg) = -0.5 + j * sqrt(3)/2
inline const Complex kAlpha{-0.5, 0.86602540378443864676372317075294};
/// a^2 = 1.0 angle(240 deg) = -0.5 - j * sqrt(3)/2
inline const Complex kAlpha2{-0.5, -0.86602540378443864676372317075294};

/// Construct a complex phasor from magnitude and angle in degrees.
[[nodiscard]] inline Complex phasor_deg(Real mag, Real angle_deg) noexcept {
    const Real rad = angle_deg * kDegToRad;
    return {mag * std::cos(rad), mag * std::sin(rad)};
}

/// Return magnitude of complex phasor.
[[nodiscard]] inline Real mag(Complex c) noexcept {
    return std::abs(c);
}

/// Return phase angle in degrees in [-180, 180].
[[nodiscard]] inline Real angle_deg(Complex c) noexcept {
    return std::arg(c) * kRadToDeg;
}

/// 3x3 Complex Matrix for phase-domain (ABC) or sequence-domain (012) multi-port modeling.
struct Matrix3x3 {
    std::array<std::array<Complex, 3>, 3> m{};

    [[nodiscard]] static Matrix3x3 zero() noexcept {
        return Matrix3x3{};
    }

    [[nodiscard]] static Matrix3x3 identity(Complex scale = {1.0, 0.0}) noexcept {
        Matrix3x3 res{};
        res.m[0][0] = scale;
        res.m[1][1] = scale;
        res.m[2][2] = scale;
        return res;
    }

    [[nodiscard]] static Matrix3x3 diagonal(Complex d0, Complex d1, Complex d2) noexcept {
        Matrix3x3 res{};
        res.m[0][0] = d0;
        res.m[1][1] = d1;
        res.m[2][2] = d2;
        return res;
    }

    Complex& operator()(std::size_t r, std::size_t c) noexcept { return m[r][c]; }
    const Complex& operator()(std::size_t r, std::size_t c) const noexcept { return m[r][c]; }

    [[nodiscard]] Matrix3x3 operator+(const Matrix3x3& rhs) const noexcept {
        Matrix3x3 out{};
        for (std::size_t i = 0; i < 3; ++i)
            for (std::size_t j = 0; j < 3; ++j)
                out.m[i][j] = m[i][j] + rhs.m[i][j];
        return out;
    }

    [[nodiscard]] Matrix3x3 operator-(const Matrix3x3& rhs) const noexcept {
        Matrix3x3 out{};
        for (std::size_t i = 0; i < 3; ++i)
            for (std::size_t j = 0; j < 3; ++j)
                out.m[i][j] = m[i][j] - rhs.m[i][j];
        return out;
    }

    [[nodiscard]] Matrix3x3 operator*(const Matrix3x3& rhs) const noexcept {
        Matrix3x3 out{};
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t k = 0; k < 3; ++k) {
                for (std::size_t j = 0; j < 3; ++j) {
                    out.m[i][j] += m[i][k] * rhs.m[k][j];
                }
            }
        }
        return out;
    }

    [[nodiscard]] Matrix3x3 inverse() const noexcept {
        const Complex a = m[0][0], b = m[0][1], c = m[0][2];
        const Complex d = m[1][0], e = m[1][1], f = m[1][2];
        const Complex g = m[2][0], h = m[2][1], i = m[2][2];

        const Complex A = (e * i - f * h);
        const Complex B = -(d * i - f * g);
        const Complex C = (d * h - e * g);
        const Complex det = a * A + b * B + c * C;
        if (std::abs(det) < 1e-18) {
            return Matrix3x3::zero();
        }
        const Complex inv_det = Complex{1.0, 0.0} / det;
        Matrix3x3 inv{};
        inv.m[0][0] = A * inv_det;
        inv.m[0][1] = (c * h - b * i) * inv_det;
        inv.m[0][2] = (b * f - c * e) * inv_det;
        inv.m[1][0] = B * inv_det;
        inv.m[1][1] = (a * i - c * g) * inv_det;
        inv.m[1][2] = (c * d - a * f) * inv_det;
        inv.m[2][0] = C * inv_det;
        inv.m[2][1] = (b * g - a * h) * inv_det;
        inv.m[2][2] = (a * e - b * d) * inv_det;
        return inv;
    }
};

struct PhaseABC;

/// Symmetrical component phasors: Zero (0), Positive (1), Negative (2).
struct Seq012 {
    Complex v0{0.0, 0.0};
    Complex v1{0.0, 0.0};
    Complex v2{0.0, 0.0};

    [[nodiscard]] PhaseABC to_abc() const noexcept;
};

/// Three-phase phasors: Phase A, Phase B, Phase C.
struct PhaseABC {
    Complex a{0.0, 0.0};
    Complex b{0.0, 0.0};
    Complex c{0.0, 0.0};

    [[nodiscard]] Complex residual_3i0() const noexcept {
        return a + b + c;
    }

    [[nodiscard]] Seq012 to_012() const noexcept {
        constexpr Real kOneThird = 1.0 / 3.0;
        return Seq012{
            (a + b + c) * kOneThird,
            (a + kAlpha * b + kAlpha2 * c) * kOneThird,
            (a + kAlpha2 * b + kAlpha * c) * kOneThird
        };
    }
};

inline PhaseABC Seq012::to_abc() const noexcept {
    return PhaseABC{
        v0 + v1 + v2,
        v0 + kAlpha2 * v1 + kAlpha * v2,
        v0 + kAlpha * v1 + kAlpha2 * v2
    };
}

/// Convert sequence impedance/admittance matrix Y_012 to phase matrix Y_ABC = T_s * Y_012 * T_s^-1
[[nodiscard]] inline Matrix3x3 seq_to_phase_matrix(const Matrix3x3& m012) noexcept {
    Matrix3x3 Ts{};
    Ts(0, 0) = 1.0; Ts(0, 1) = 1.0;     Ts(0, 2) = 1.0;
    Ts(1, 0) = 1.0; Ts(1, 1) = kAlpha2; Ts(1, 2) = kAlpha;
    Ts(2, 0) = 1.0; Ts(2, 1) = kAlpha;  Ts(2, 2) = kAlpha2;

    constexpr Real kOneThird = 1.0 / 3.0;
    Matrix3x3 Ts_inv{};
    Ts_inv(0, 0) = kOneThird; Ts_inv(0, 1) = kOneThird;           Ts_inv(0, 2) = kOneThird;
    Ts_inv(1, 0) = kOneThird; Ts_inv(1, 1) = kAlpha * kOneThird;  Ts_inv(1, 2) = kAlpha2 * kOneThird;
    Ts_inv(2, 0) = kOneThird; Ts_inv(2, 1) = kAlpha2 * kOneThird; Ts_inv(2, 2) = kAlpha * kOneThird;

    return Ts * m012 * Ts_inv;
}

/// Convert phase matrix Y_ABC to sequence matrix Y_012 = T_s^-1 * Y_ABC * T_s
[[nodiscard]] inline Matrix3x3 phase_to_seq_matrix(const Matrix3x3& mabc) noexcept {
    Matrix3x3 Ts{};
    Ts(0, 0) = 1.0; Ts(0, 1) = 1.0;     Ts(0, 2) = 1.0;
    Ts(1, 0) = 1.0; Ts(1, 1) = kAlpha2; Ts(1, 2) = kAlpha;
    Ts(2, 0) = 1.0; Ts(2, 1) = kAlpha;  Ts(2, 2) = kAlpha2;

    constexpr Real kOneThird = 1.0 / 3.0;
    Matrix3x3 Ts_inv{};
    Ts_inv(0, 0) = kOneThird; Ts_inv(0, 1) = kOneThird;           Ts_inv(0, 2) = kOneThird;
    Ts_inv(1, 0) = kOneThird; Ts_inv(1, 1) = kAlpha * kOneThird;  Ts_inv(1, 2) = kAlpha2 * kOneThird;
    Ts_inv(2, 0) = kOneThird; Ts_inv(2, 1) = kAlpha2 * kOneThird; Ts_inv(2, 2) = kAlpha * kOneThird;

    return Ts_inv * mabc * Ts;
}

} // namespace vale
