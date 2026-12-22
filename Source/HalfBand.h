// Linear-phase half-band filters: the converter's interpolator, and the capture filter that brings
// the analogue signal back to the host rate.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace da2
{
class HalfBand
{
public:
    // passEdge is a fraction of the lower of the two sample rates. The stopband starts at 1 - passEdge.
    void design (double passEdge, double stopDb)
    {
        const double halfTurn = 3.14159265358979323846;
        const double width = halfTurn * (1.0 - 2.0 * passEdge);
        const double beta = 0.1102 * (stopDb - 8.7);
        const int order = (int) std::ceil ((stopDb - 7.95) / (2.285 * width));
        half = std::max (2, (order / 2 + 2) / 2);              // non-zero taps on each side
        const int centre = 2 * half - 1;                       // group delay at the higher rate

        taps.assign ((size_t) (2 * half), 0.0);
        double sum = 0.0;
        for (int i = 0; i < 2 * half; ++i)
        {
            const double t = 2.0 * i - centre;
            const double r = t / (centre + 1.0);
            taps[(size_t) i] = std::sin (0.5 * halfTurn * t) / (halfTurn * t) * bessel (beta * std::sqrt (1.0 - r * r)) / bessel (beta);
            sum += taps[(size_t) i];
        }
        for (auto& t : taps) t *= 0.5 / sum;
        history.assign ((size_t) (4 * half), 0.0);
        centreLine.assign ((size_t) half, 0.0);
        reset();
    }

    void reset()
    {
        std::fill (history.begin(), history.end(), 0.0);
        std::fill (centreLine.begin(), centreLine.end(), 0.0);
        pos = 0; linePos = 0;
    }

    int delayAtHigherRate() const { return 2 * half - 1; }

    void up (double in, double& first, double& second) noexcept
    {
        push (in);
        const double* h = history.data() + pos;
        first = 2.0 * convolve (h);
        second = h[half - 1];
    }

    double down (double first, double second) noexcept
    {
        push (first);
        const double held = centreLine[(size_t) linePos];
        centreLine[(size_t) linePos] = second;
        linePos = linePos + 1 == half ? 0 : linePos + 1;
        return convolve (history.data() + pos) + 0.5 * held;
    }

private:
    static double bessel (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 200 && term > sum * 1.0e-18; ++k) { term *= (0.5 * x / k) * (0.5 * x / k); sum += term; }
        return sum;
    }

    void push (double v) noexcept
    {
        const int n = 2 * half;
        pos = pos == 0 ? n - 1 : pos - 1;
        history[(size_t) pos] = history[(size_t) (pos + n)] = v;
    }

    double convolve (const double* h) const noexcept
    {
        double sum = 0.0;
        const int n = 2 * half;
        for (int i = 0; i < half; ++i) sum += taps[(size_t) i] * (h[i] + h[n - 1 - i]);
        return sum;
    }

    std::vector<double> taps, history, centreLine;
    int half = 0, pos = 0, linePos = 0;
};
}
