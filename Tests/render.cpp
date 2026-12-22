// Command-line harness.
//   render process <rate> <in.f64> <out.f64> [24]   interleaved stereo doubles through the converter,
//                                              at full resolution or with the 24-bit dithered input
//   render circuit <rate> <in.f64> <out.f64>   one leg voltage through the nominal analogue stage
//   render ac                                  small-signal response and impedances of the nominal stage
//   render parts                               the bill of materials, tab separated
#include "../Source/Converter.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace da2;

static std::vector<double> load (const char* path)
{
    FILE* f = std::fopen (path, "rb");
    if (f == nullptr) { std::fprintf (stderr, "cannot open %s\n", path); std::exit (1); }
    std::fseek (f, 0, SEEK_END);
    std::vector<double> d ((size_t) std::ftell (f) / sizeof (double));
    std::rewind (f);
    if (std::fread (d.data(), sizeof (double), d.size(), f) != d.size()) std::exit (1);
    std::fclose (f);
    return d;
}

static void save (const char* path, const std::vector<double>& d)
{
    FILE* f = std::fopen (path, "wb");
    if (f == nullptr || std::fwrite (d.data(), sizeof (double), d.size(), f) != d.size()) std::exit (1);
    std::fclose (f);
}

int main (int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "process" && (argc == 5 || argc == 6))
    {
        auto d = load (argv[3]);
        Converter converter;
        const double rate = std::atof (argv[2]);
        converter.prepare (rate);
        if (argc == 6) converter.setInputWord (InputWord::Dithered24);
        const auto start = std::chrono::steady_clock::now();
        for (size_t i = 0; i + 1 < d.size(); i += 2) converter.process (d[i], d[i + 1]);
        const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        std::printf ("latency %d cpu %.4f\n", converter.latencySamples(), took / ((double) d.size() / 2.0 / rate));
        save (argv[4], d);
        return 0;
    }
    if (mode == "circuit" && argc == 5)
    {
        auto d = load (argv[3]);
        CircuitSolver c;
        c.prepare (std::atof (argv[2]), 0);
        for (auto& v : d) v = c.process (v, -v, 0.0);
        save (argv[4], d);
        return 0;
    }
    if (mode == "ac")
    {
        CircuitSolver c;
        c.prepare (384000.0, 0);
        for (int i = 0; i <= 700; ++i)
        {
            const double hz = 0.01 * std::pow (10.0, i / 100.0);
            const auto h = c.response (hz, 0.5, -0.5, 0.0);
            std::printf ("ac\t%.9g\t%.15g\t%.15g\n", hz, h.real(), h.imag());
        }
        std::printf ("zdiff\t%.6g\nzsingle\t%.6g\nnoise\t%.6g\n",
                     c.impedance (1000.0, HOT, COLD), c.impedance (1000.0, HOT, GND), c.noiseDensity (1000.0));
        return 0;
    }
    if (mode == "parts")
    {
        for (const auto& p : parts)
            std::printf ("%s\t%c\t%d\t%d\t%.9g\t%g\t%s\t%s\n", p.ref, p.kind == Kind::Resistor ? 'R' : 'C', p.a, p.b,
                         p.value, p.tolerance,
                         p.source == Source::Documented ? "documented" : p.source == Source::Inferred ? "inferred" : "external",
                         p.role);
        for (const auto& u : opAmps)
            std::printf ("%s\tU\t%d\t%d\t%d\t%.9g\t%.9g\t%.9g\t%.9g\t%s\n", u.ref, u.plus, u.minus, u.out, u.gbw, u.slew, u.dcGain, u.noise, u.role);
        return 0;
    }
    std::fprintf (stderr, "see the usage notes at the top of render.cpp\n");
    return 1;
}
