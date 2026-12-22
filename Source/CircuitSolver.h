// Time-domain solver for the analogue output stage in Components.h.
//
// Modified nodal analysis with trapezoidal integration. The linear network is solved exactly once
// per sample rate. The op-amps are integrators with a tanh input stage, so finite bandwidth and
// slew limiting are part of the circuit rather than added on afterwards. Their nonlinear part is
// iterated to convergence on every sample.
#pragma once

#include "Components.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace da2
{
inline constexpr double pi = 3.14159265358979323846;

class CircuitSolver
{
public:
    static constexpr int numInputs = 3;
    static constexpr int size = (numNodes - 1) + numInputs + numOpAmps;

    // unit selects the tolerance draw. 0 gives nominal values.
    void prepare (double sampleRate, std::uint32_t unit)
    {
        drawValues (unit);
        const double halfT = 0.5 / sampleRate;

        std::vector<double> s ((size_t) (size * size), 0.0);
        auto at = [&] (int r, int c) -> double& { return s[(size_t) (r * size + c)]; };

        int capIndex = 0;
        for (int i = 0; i < numParts; ++i)
        {
            const bool cap = parts[i].kind == Kind::Capacitor;
            const double g = cap ? values[(size_t) i] / halfT : 1.0 / values[(size_t) i];
            stamp (at, parts[i].a, parts[i].b, g);
            if (cap)
                caps[(size_t) capIndex++] = { parts[i].a, parts[i].b, g };
        }

        stampSources (at);
        for (int k = 0; k < numOpAmps; ++k)
        {
            const auto& u = opAmps[k];
            const int row = opRow (k);
            const double wu = 2.0 * pi * u.gbw;
            at (row, u.out - 1) += 1.0 + halfT * wu / u.dcGain;
            if (u.plus  != GND) at (row, u.plus  - 1) -= halfT * wu;
            if (u.minus != GND) at (row, u.minus - 1) += halfT * wu;
            unity[(size_t) k] = wu;
            slew[(size_t) k] = u.slew;
        }

        const auto inv = invert (s);
        auto iv = [&] (int r, int c) { return inv[(size_t) (r * size + c)]; };

        // Response of the voltage between two nodes to a right-hand-side column
        auto diff = [&] (int a, int b, auto column)
        {
            return (a == GND ? 0.0 : column (a - 1)) - (b == GND ? 0.0 : column (b - 1));
        };
        auto stateColumn = [&] (int j)
        {
            return [&, j] (int r)
            {
                if (j >= numCaps) return iv (r, opRow (j - numCaps));
                const auto& c = caps[(size_t) j];
                return (c.a == GND ? 0.0 : iv (r, c.a - 1)) - (c.b == GND ? 0.0 : iv (r, c.b - 1));
            };
        };
        auto inputColumn = [&] (int j) { return [&, j] (int r) { return iv (r, inputRow (j)); }; };
        auto driveColumn = [&] (int j) { return [&, j] (int r) { return halfT * iv (r, opRow (j)); }; };

        // One row per quantity needed each sample: next states, op-amp input voltages, output.
        // Stored by column, so that the per-sample products vectorise.
        for (auto& column : fromState) column.fill (0.0);
        for (auto& column : fromInput) column.fill (0.0);
        for (auto& column : fromDrive) column.fill (0.0);
        auto fill = [&] (int row, int a, int b, double scale)
        {
            for (int j = 0; j < numStates; ++j) fromState[(size_t) j][(size_t) row] = scale * diff (a, b, stateColumn (j));
            for (int j = 0; j < numInputs; ++j) fromInput[(size_t) j][(size_t) row] = scale * diff (a, b, inputColumn (j));
            for (int j = 0; j < numOpAmps; ++j) fromDrive[(size_t) j][(size_t) row] = scale * diff (a, b, driveColumn (j));
        };

        for (int i = 0; i < numCaps; ++i)
            fill (i, caps[(size_t) i].a, caps[(size_t) i].b, 2.0 * caps[(size_t) i].g);
        for (int k = 0; k < numOpAmps; ++k)
        {
            fill (numCaps + k, opAmps[k].out, GND, 2.0);
            fill (senseRow + k, opAmps[k].plus, opAmps[k].minus, 1.0);
            perSlew[(size_t) k] = unity[(size_t) k] / slew[(size_t) k];
            selfGain[(size_t) k] = std::abs (fromDrive[(size_t) k][(size_t) (senseRow + k)]);
        }
        fill (outRow, HOT, COLD, 1.0);
        for (int j = 0; j < numStates; ++j)
            fromState[(size_t) j][(size_t) j] -= 1.0;
        reset();
    }

    void reset() { state.fill (0.0); drive.fill (0.0); }

    // Voltages of the two converter legs and of the other channel's converter. Returns hot minus cold.
    double process (double dacP, double dacN, double dacOther) noexcept
    {
        const double u[numInputs] = { dacP, dacN, dacOther };
        alignas (32) std::array<double, numRows> y {};
        accumulate (y, fromState, state.data());
        accumulate (y, fromInput, u);

        if (! solveGently (y)) solveHard (y);

        accumulate (y, fromDrive, drive.data());
        std::copy_n (y.begin(), numStates, state.begin());
        return y[outRow];
    }

    // Continuous-time small-signal transfer from the converter to the XLR
    std::complex<double> response (double hz, double dacP, double dacN, double dacOther) const
    {
        auto b = std::vector<std::complex<double>> ((size_t) size);
        b[(size_t) inputRow (0)] = dacP;
        b[(size_t) inputRow (1)] = dacN;
        b[(size_t) inputRow (2)] = dacOther;
        const auto x = solveAc (hz, b);
        return x[HOT - 1] - x[COLD - 1];
    }

    // Impedance between two nodes with the converter silent. Includes the external load.
    double impedance (double hz, int a, int b) const
    {
        auto rhs = std::vector<std::complex<double>> ((size_t) size);
        if (a != GND) rhs[(size_t) (a - 1)] += 1.0;
        if (b != GND) rhs[(size_t) (b - 1)] -= 1.0;
        const auto x = solveAc (hz, rhs);
        auto v = [&] (int n) { return n == GND ? std::complex<double>() : x[(size_t) (n - 1)]; };
        return std::abs (v (a) - v (b));
    }

    // Output noise density in V/rtHz: thermal noise of every resistor plus each op-amp's own noise
    double noiseDensity (double hz) const
    {
        double power = 0.0;
        for (int i = 0; i < numParts; ++i)
        {
            if (parts[i].kind != Kind::Resistor || parts[i].source == Source::Stray) continue;
            auto rhs = std::vector<std::complex<double>> ((size_t) size);
            if (parts[i].a != GND) rhs[(size_t) (parts[i].a - 1)] += 1.0;
            if (parts[i].b != GND) rhs[(size_t) (parts[i].b - 1)] -= 1.0;
            const auto x = solveAc (hz, rhs);
            power += std::norm (x[HOT - 1] - x[COLD - 1]) * 4.0 * 1.380649e-23 * 310.0 / values[(size_t) i];
        }
        for (int k = 0; k < numOpAmps; ++k)
        {
            auto rhs = std::vector<std::complex<double>> ((size_t) size);
            rhs[(size_t) opRow (k)] = 2.0 * pi * opAmps[k].gbw * opAmps[k].noise;
            const auto x = solveAc (hz, rhs);
            power += std::norm (x[HOT - 1] - x[COLD - 1]);
        }
        return std::sqrt (power);
    }

    double value (int part) const { return values[(size_t) part]; }

private:
    static constexpr int numCaps = countCaps();
    static constexpr int numStates = numCaps + numOpAmps;
    static constexpr int senseRow = numStates;
    static constexpr int outRow = senseRow + numOpAmps;
    static constexpr int numRows = (outRow + 4) / 4 * 4;
    struct Cap { int a, b; double g; };

    static constexpr int inputRow (int j) { return (numNodes - 1) + j; }
    static constexpr int opRow (int k)    { return (numNodes - 1) + numInputs + k; }

    // y += columns * x, a few rows at a time so that the running sums stay in registers
    template <size_t numColumns>
    static void accumulate (std::array<double, numRows>& y,
                            const std::array<std::array<double, numRows>, numColumns>& columns, const double* x) noexcept
    {
        for (size_t row = 0; row < (size_t) numRows; row += 4)
        {
            double a = y[row], b = y[row + 1], c = y[row + 2], d = y[row + 3];
            for (size_t j = 0; j < numColumns; ++j)
            {
                const double* m = columns[j].data() + row;
                a += m[0] * x[j]; b += m[1] * x[j]; c += m[2] * x[j]; d += m[3] * x[j];
            }
            y[row] = a; y[row + 1] = b; y[row + 2] = c; y[row + 3] = d;
        }
    }

    // Ordinary programme: the amplifiers are far from slewing, so all five are updated together.
    // Returns false when any of them is working hard enough to need the full solver.
    bool solveGently (const std::array<double, numRows>& y) noexcept
    {
        for (int pass = 0; pass < 6; ++pass)
        {
            double v[numOpAmps], next[numOpAmps], largest = 0.0, change = 0.0;
            for (int k = 0; k < numOpAmps; ++k) v[k] = y[(size_t) (senseRow + k)];
            for (int j = 0; j < numOpAmps; ++j)
                for (int k = 0; k < numOpAmps; ++k)
                    v[k] += fromDrive[(size_t) j][(size_t) (senseRow + k)] * drive[(size_t) j];
            for (int k = 0; k < numOpAmps; ++k)
            {
                const double x = v[k] * perSlew[(size_t) k], x2 = x * x;
                next[k] = slew[(size_t) k] * x * x2 * series (x2);
                largest = std::max (largest, x2);
                change = std::max (change, std::abs (next[k] - drive[(size_t) k]) * selfGain[(size_t) k]);
            }
            if (largest > 0.01) return false;
            for (int k = 0; k < numOpAmps; ++k) drive[(size_t) k] = next[k];
            if (change < 1.0e-12) return true;
        }
        return false;
    }

    // Gauss-Seidel sweeps with a Newton step on each amplifier's own feedback
    void solveHard (const std::array<double, numRows>& y) noexcept
    {
        for (int pass = 0; pass < 24; ++pass)
        {
            double change = 0.0;
            for (int k = 0; k < numOpAmps; ++k)
            {
                const size_t row = (size_t) (senseRow + k);
                double v = y[row];
                for (int j = 0; j < numOpAmps; ++j) v += fromDrive[(size_t) j][row] * drive[(size_t) j];
                const double own = fromDrive[(size_t) k][row];
                double excess, slope;
                limiter (v * perSlew[(size_t) k], excess, slope);
                const double step = (slew[(size_t) k] * excess - drive[(size_t) k]) / (1.0 - unity[(size_t) k] * slope * own);
                drive[(size_t) k] += step;
                change = std::max (change, std::abs (step * own));
            }
            if (change < 1.0e-12) break;
        }
    }

    // (tanh(x) - x) / x^3 as a function of x^2
    static double series (double x2) noexcept
    {
        return -1.0 / 3.0 + x2 * (2.0 / 15.0 + x2 * (-17.0 / 315.0 + x2 * 62.0 / 2835.0));
    }

    // tanh(x) - x and its slope. The series keeps full precision at ordinary signal levels.
    static void limiter (double x, double& excess, double& slope) noexcept
    {
        const double x2 = x * x;
        if (x2 < 0.01)
        {
            excess = x * x2 * series (x2);
            slope  = x2 * (-1.0 + x2 * (2.0 / 3.0 - x2 * 17.0 / 45.0));
            return;
        }
        const double t = std::tanh (x);
        excess = t - x;
        slope = -t * t;
    }

    template <typename At>
    static void stamp (At& at, int a, int b, double g)
    {
        if (a != GND) at (a - 1, a - 1) += g;
        if (b != GND) at (b - 1, b - 1) += g;
        if (a != GND && b != GND) { at (a - 1, b - 1) -= g; at (b - 1, a - 1) -= g; }
    }

    template <typename At>
    static void stampSources (At& at)
    {
        const int nodes[numInputs] = { DACP, DACN, DACX };
        for (int j = 0; j < numInputs; ++j)
        {
            at (nodes[j] - 1, inputRow (j)) += 1.0;
            at (inputRow (j), nodes[j] - 1) += 1.0;
        }
        for (int k = 0; k < numOpAmps; ++k)
            at (opAmps[k].out - 1, opRow (k)) += 1.0;
    }

    void drawValues (std::uint32_t unit)
    {
        std::uint32_t x = unit * 2654435761u + 1u;
        for (int i = 0; i < numParts; ++i)
        {
            double sum = 0.0;
            for (int n = 0; n < 6; ++n)
            {
                x ^= x << 13; x ^= x >> 17; x ^= x << 5;
                sum += (double) x / 4294967296.0 - 0.5;
            }
            values[(size_t) i] = parts[i].value * (1.0 + (unit == 0 ? 0.0 : parts[i].tolerance * sum / 3.0));
        }
    }

    template <typename T>
    static void eliminate (std::vector<T>& m, std::vector<T>& rhs, int columns)
    {
        for (int c = 0; c < size; ++c)
        {
            int p = c;
            for (int r = c + 1; r < size; ++r)
                if (std::abs (m[(size_t) (r * size + c)]) > std::abs (m[(size_t) (p * size + c)])) p = r;
            if (std::abs (m[(size_t) (p * size + c)]) < 1.0e-30) throw std::runtime_error ("singular circuit");
            for (int k = 0; k < size; ++k)    std::swap (m[(size_t) (p * size + k)], m[(size_t) (c * size + k)]);
            for (int k = 0; k < columns; ++k) std::swap (rhs[(size_t) (p * columns + k)], rhs[(size_t) (c * columns + k)]);
            const T d = T (1.0) / m[(size_t) (c * size + c)];
            for (int k = 0; k < size; ++k)    m[(size_t) (c * size + k)] *= d;
            for (int k = 0; k < columns; ++k) rhs[(size_t) (c * columns + k)] *= d;
            for (int r = 0; r < size; ++r)
            {
                const T f = m[(size_t) (r * size + c)];
                if (r == c || std::abs (f) < 1.0e-300) continue;
                for (int k = 0; k < size; ++k)    m[(size_t) (r * size + k)] -= f * m[(size_t) (c * size + k)];
                for (int k = 0; k < columns; ++k) rhs[(size_t) (r * columns + k)] -= f * rhs[(size_t) (c * columns + k)];
            }
        }
    }

    static std::vector<double> invert (std::vector<double> m)
    {
        std::vector<double> id ((size_t) (size * size), 0.0);
        for (int i = 0; i < size; ++i) id[(size_t) (i * size + i)] = 1.0;
        eliminate (m, id, size);
        return id;
    }

    std::vector<std::complex<double>> solveAc (double hz, std::vector<std::complex<double>> rhs) const
    {
        using C = std::complex<double>;
        const C jw (0.0, 2.0 * pi * hz);
        std::vector<C> m ((size_t) (size * size));
        auto at = [&] (int r, int c) -> C& { return m[(size_t) (r * size + c)]; };
        for (int i = 0; i < numParts; ++i)
        {
            const C g = parts[i].kind == Kind::Capacitor ? jw * values[(size_t) i] : C (1.0 / values[(size_t) i]);
            const int a = parts[i].a, b = parts[i].b;
            if (a != GND) at (a - 1, a - 1) += g;
            if (b != GND) at (b - 1, b - 1) += g;
            if (a != GND && b != GND) { at (a - 1, b - 1) -= g; at (b - 1, a - 1) -= g; }
        }
        stampSources (at);
        for (int k = 0; k < numOpAmps; ++k)
        {
            const auto& u = opAmps[k];
            const double wu = 2.0 * pi * u.gbw;
            at (opRow (k), u.out - 1) += jw + wu / u.dcGain;
            if (u.plus  != GND) at (opRow (k), u.plus  - 1) -= wu;
            if (u.minus != GND) at (opRow (k), u.minus - 1) += wu;
        }
        eliminate (m, rhs, 1);
        return rhs;
    }

    std::array<double, numParts> values {};
    std::array<Cap, numCaps> caps {};

    std::array<double, numStates> state {};
    std::array<double, numOpAmps> drive {}, unity {}, slew {}, perSlew {}, selfGain {};
    alignas (32) std::array<std::array<double, numRows>, numStates> fromState {};
    alignas (32) std::array<std::array<double, numRows>, numInputs> fromInput {};
    alignas (32) std::array<std::array<double, numRows>, numOpAmps> fromDrive {};
};
}
