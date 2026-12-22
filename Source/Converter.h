// The complete converter: digital input, digital filter, clock, converter core, analogue stage.
#pragma once

#include "CircuitSolver.h"
#include "HalfBand.h"
#include "WarpCorrection.h"

namespace da2
{
// What reaches the converter. Everything after the input runs in 64-bit floating point either way.
enum class InputWord
{
    Full,                       // the host's samples exactly as they arrive, 32-bit or 64-bit float
    Dithered24                  // a 24-bit digital cable, as on the hardware, with the dither it needs
};

class Converter
{
public:
    void prepare (double sampleRate, std::uint32_t unit = 177)
    {
        stages = sampleRate < 64000.0 ? 3 : sampleRate < 128000.0 ? 2 : sampleRate < 256000.0 ? 1 : 0;
        const double rate = sampleRate * (1 << stages);

        const int latencyHigh = designFilters();
        // Pad to a whole number of host samples, so that delay compensation in the host is exact
        latency = (latencyHigh + (1 << stages) - 1) >> stages;
        padding = (latency << stages) - latencyHigh;

        // Bench alignment: 0 dBFS is made to read exactly 0 dBFS at 1 kHz, as a trimmed unit would
        for (int c = 0; c < 2; ++c)
        {
            auto& ch = channels[c];
            ch.circuit.prepare (rate, unit == 0 ? 0u : unit * 2u + (unsigned) c);
            ch.warp.design (ch.circuit, rate);
            fullScaleVolts[c] = std::abs (ch.circuit.response (1000.0, spec.legVolts, -spec.legVolts, 0.0));
            const double analogue = ch.circuit.noiseDensity (1000.0) / fullScaleVolts[c] * std::sqrt (0.5 * rate);
            const double total = std::pow (10.0, spec.noiseDb / 20.0) * std::sqrt (0.5)
                                 * std::sqrt (0.5 * rate / 19980.0);
            // The 24-bit word and its dither contribute their own share before the converter
            const double word = std::ldexp (1.0, -23) * 0.5 * std::sqrt (0.5 * rate / (0.5 * sampleRate));
            // Total noise meets the published figure with either input word
            ch.noise[(int) InputWord::Full] = std::sqrt (std::max (analogue * analogue, total * total));
            ch.noise[(int) InputWord::Dithered24] = std::sqrt (std::max (analogue * analogue, total * total - word * word));
        }

        second = 2.0 * std::pow (10.0, spec.secondDb / 20.0);
        third  = 4.0 * std::pow (10.0, spec.thirdDb / 20.0);

        // Oscillator wander held in check by the clock loop
        clockPole = std::exp (-2.0 * pi * spec.loopCornerHz / rate);
        clockDrive = spec.jitterSeconds * std::sqrt (1.0 - clockPole * clockPole);
        slopeScale = 0.5 * rate;
        reset();
    }

    void reset()
    {
        for (auto& ch : channels)
        {
            ch.circuit.reset();
            ch.warp.reset();
            for (auto& f : ch.up) f.reset();
            for (auto& f : ch.down) f.reset();
            ch.z1 = ch.z2 = 0.0;
            ch.pad.fill (0.0);
        }
        clock = 0.0;
        random = 0x9E3779B97F4A7C15ull;
    }

    // Latency and level are the same for both, so this can change while audio is running
    void setInputWord (InputWord w) noexcept { inputWord = w; }

    int latencySamples() const { return latency; }
    double fullScaleVoltage (int c) const { return fullScaleVolts[c]; }
    const CircuitSolver& circuit (int c) const { return channels[c].circuit; }
    ConverterSpec spec;

    void process (double& left, double& right) noexcept
    {
        double buf[2][8];
        const double in[2] = { left, right };
        const int n = 1 << stages;
        for (int c = 0; c < 2; ++c)
        {
            buf[c][0] = receive (in[c]);
            // Interpolate in order, so that each filter sees its samples in time sequence
            for (int s = 0; s < stages; ++s)
            {
                const int m = 1 << s;
                for (int i = 0; i < m; ++i) scratch[i] = buf[c][i];
                for (int i = 0; i < m; ++i) channels[c].up[s].up (scratch[i], buf[c][2 * i], buf[c][2 * i + 1]);
            }
        }

        for (int i = 0; i < n; ++i)
        {
            clock = clock * clockPole + clockDrive * gaussian();
            double leg[2];
            for (int c = 0; c < 2; ++c)
            {
                auto& ch = channels[c];
                ch.pad[(size_t) (padIndex & 7)] = buf[c][i];
                const double x = ch.pad[(size_t) ((padIndex - (unsigned) padding) & 7)];
                // Timing error displaces the sample along the signal's slope
                double y = ch.z1 + clock * slopeScale * (x - ch.z2);
                ch.z2 = ch.z1; ch.z1 = x;
                y += y * y * (second + third * y);
                leg[c] = y * spec.legVolts;
            }
            ++padIndex;
            for (int c = 0; c < 2; ++c)
                buf[c][i] = channels[c].warp.process (channels[c].circuit.process (leg[c], -leg[c], leg[1 - c])) / fullScaleVolts[c]
                            + channels[c].noise[(int) inputWord] * gaussian();
        }

        for (int c = 0; c < 2; ++c)
            for (int s = stages - 1; s >= 0; --s)
                for (int i = 0; i < (1 << s); ++i)
                    buf[c][i] = channels[c].down[s].down (buf[c][2 * i], buf[c][2 * i + 1]);

        left = buf[0][0];
        right = buf[1][0];
    }

private:
    struct Channel
    {
        CircuitSolver circuit;
        WarpCorrection warp;
        HalfBand up[3], down[3];
        std::array<double, 8> pad {};
        double z1 = 0.0, z2 = 0.0;
        double noise[2] { 0.0, 0.0 };                          // one level for each InputWord
    };

    int designFilters()
    {
        int delay = 1 + WarpCorrection::delay;                                     // the slope estimate looks one sample ahead
        for (int s = 0; s < stages; ++s)
        {
            const double edge = std::ldexp (1.0, -s);
            for (auto& ch : channels)
            {
                ch.up[s].design (spec.passEdge * edge, spec.stopDb);
                ch.down[s].design (0.476 * edge, 130.0);
            }
            const int scale = 1 << (stages - 1 - s);
            delay += channels[0].up[s].delayAtHigherRate() * scale;
            delay += (channels[0].down[s].delayAtHigherRate()) * scale;
        }
        return delay;
    }

    std::uint64_t next() noexcept
    {
        random ^= random << 13; random ^= random >> 7; random ^= random << 17;
        return random;
    }

    // Unit variance, close to normal
    double gaussian() noexcept
    {
        const std::uint64_t a = next(), b = next();
        double sum = 0.0;
        for (int s = 0; s < 64; s += 16) sum += (double) ((a >> s) & 0xffff) + (double) ((b >> s) & 0xffff);
        return (sum - 262140.0) * (1.0 / 53509.9);              // sqrt (8 / 12) * 65536
    }

    // A digital input cannot exceed full scale, whatever its word length
    double receive (double x) noexcept
    {
        const std::uint64_t r = next();                        // drawn in both modes, so the noise that follows is identical
        if (inputWord == InputWord::Full) return std::min (1.0, std::max (-1.0, x));
        const double dither = ((double) (r >> 40) - (double) ((r >> 16) & 0xffffff)) * (1.0 / 16777216.0);
        const double word = std::floor (x * 8388608.0 + dither + 0.5);
        return std::min (8388607.0, std::max (-8388608.0, word)) * (1.0 / 8388608.0);
    }

    Channel channels[2];
    InputWord inputWord = InputWord::Full;
    double fullScaleVolts[2] { 1.0, 1.0 };
    double scratch[8] {};
    double second = 0.0, third = 0.0, clock = 0.0, clockPole = 0.0, clockDrive = 0.0, slopeScale = 0.0;
    std::uint64_t random = 0x9E3779B97F4A7C15ull;
    int stages = 0, latency = 0, padding = 0;
    unsigned padIndex = 0;
};
}
