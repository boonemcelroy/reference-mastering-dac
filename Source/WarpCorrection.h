// Restores the true frequency response of the analogue stage.
//
// Stepping a circuit through time squeezes its response towards the top of the band: the solver's
// output at frequency f is the circuit's response at (rate / pi) * tan (pi f / rate). At 20 kHz the
// error is around a hundredth of a decibel, but in a 352.8 kHz session it reaches whole decibels at
// ultrasonic frequencies. Both responses are known exactly, so a short filter supplies the difference.
#pragma once

#include "CircuitSolver.h"

namespace da2
{
class WarpCorrection
{
public:
    static constexpr int numTaps = 32;
    static constexpr int delay = 12;                            // samples at the internal rate

    void design (const CircuitSolver& circuit, double rate)
    {
        using C = std::complex<double>;
        constexpr int points = 200;
        constexpr double top = 0.34;                            // exact up to here, as a fraction of the rate
        std::vector<double> normal ((size_t) (numTaps * numTaps), 0.0), rhs ((size_t) numTaps, 0.0);

        for (int i = 0; i < points; ++i)
        {
            const double f = 0.5 * (i + 0.5) / points;
            const double matched = std::min (f, top);           // hold the correction level above that
            const double hz = matched * rate;
            const C actual = circuit.response (hz, 1.0, -1.0, 0.0);
            const C stepped = circuit.response (rate / pi * std::tan (pi * matched), 1.0, -1.0, 0.0);
            C ratio = actual / stepped;
            // Above the matched band only the size matters, so let the phase run on smoothly
            if (f > top) ratio = std::polar (std::abs (ratio), std::arg (ratio) * (0.5 - f) / (0.5 - top));
            const C target = ratio * std::polar (1.0, -2.0 * pi * f * delay);
            const double weight = f <= top ? 1.0 : 1.0e-5;

            for (int a = 0; a < numTaps; ++a)
            {
                const C ea = std::polar (1.0, -2.0 * pi * f * a);
                rhs[(size_t) a] += weight * (ea.real() * target.real() + ea.imag() * target.imag());
                for (int b = 0; b < numTaps; ++b)
                    normal[(size_t) (a * numTaps + b)] += weight * std::cos (2.0 * pi * f * (a - b));
            }
        }
        for (int a = 0; a < numTaps; ++a) normal[(size_t) (a * numTaps + a)] += 1.0e-9;
        solve (normal, rhs);
        // Both responses are identical at DC, so the correction must pass it at exactly unity
        double sum = 0.0;
        for (const double t : rhs) sum += t;
        for (int a = 0; a < numTaps; ++a) taps[(size_t) a] = rhs[(size_t) a] / sum;
        reset();
    }

    void reset() { history.fill (0.0); pos = 0; }

    double process (double x) noexcept
    {
        pos = pos == 0 ? numTaps - 1 : pos - 1;
        history[(size_t) pos] = history[(size_t) (pos + numTaps)] = x;
        const double* h = history.data() + pos;
        double a = 0.0, b = 0.0, c = 0.0, d = 0.0;
        for (int i = 0; i < numTaps; i += 4)
        {
            a += taps[(size_t) i] * h[i];         b += taps[(size_t) i + 1] * h[i + 1];
            c += taps[(size_t) i + 2] * h[i + 2]; d += taps[(size_t) i + 3] * h[i + 3];
        }
        return (a + b) + (c + d);
    }

private:
    // Symmetric positive definite system, by Cholesky factorisation
    static void solve (std::vector<double>& m, std::vector<double>& x)
    {
        constexpr int n = numTaps;
        auto at = [&] (int r, int c) -> double& { return m[(size_t) (r * n + c)]; };
        for (int j = 0; j < n; ++j)
        {
            for (int k = 0; k < j; ++k) at (j, j) -= at (j, k) * at (j, k);
            at (j, j) = std::sqrt (at (j, j));
            for (int i = j + 1; i < n; ++i)
            {
                for (int k = 0; k < j; ++k) at (i, j) -= at (i, k) * at (j, k);
                at (i, j) /= at (j, j);
            }
        }
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < i; ++k) x[(size_t) i] -= at (i, k) * x[(size_t) k];
            x[(size_t) i] /= at (i, i);
        }
        for (int i = n - 1; i >= 0; --i)
        {
            for (int k = i + 1; k < n; ++k) x[(size_t) i] -= at (k, i) * x[(size_t) k];
            x[(size_t) i] /= at (i, i);
        }
    }

    std::array<double, numTaps> taps {};
    std::array<double, 2 * numTaps> history {};
    int pos = 0;
};
}
