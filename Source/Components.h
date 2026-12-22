// Bill of materials for one channel of the converter's analogue path.
//
// Every part here is an individual entry that the solver in CircuitSolver.h stamps into its
// equations. Change a value and the response, noise, distortion and output impedance follow.
//
// Provenance:
//   Documented - follows directly from a published figure for the hardware
//   Inferred   - no public schematic exists; a period-correct value chosen to meet the published figures
//   Stray      - parasitic or external load, sized from a published limit or normal studio practice
#pragma once

namespace da2
{
enum class Source { Documented, Inferred, Stray };
enum class Kind { Resistor, Capacitor };

// Circuit nodes. GND is the floating local ground of the isolated output section.
enum Node : int
{
    GND = 0,
    DACP, DACN, DACX,          // converter legs, and the neighbouring channel's converter
    P1, N1, UP, UN, F1,        // reconstruction filter
    S2, G2,                    // gain stage summing node and output
    SVP, SVN, SVO,             // DC servo
    ATT, OA,                   // attenuator tap and hot driver output
    I3, OB,                    // inverter summing node and cold driver output
    HOT, COLD,                 // XLR pins 2 and 3
    numNodes
};

struct Part
{
    const char* ref;
    Kind kind;
    int a, b;
    double value;              // ohms or farads
    double tolerance;          // fraction, one-sigma-limited to this bound
    Source source;
    const char* role;
};

struct OpAmp
{
    const char* ref;
    int plus, minus, out;
    double gbw;                // Hz
    double slew;               // V/s
    double dcGain;             // V/V
    double noise;              // V/rtHz
    const char* role;
};

inline constexpr Part parts[] =
{
    // Converter output impedance and 2-pole differential multiple-feedback filter: 60 kHz, Butterworth
    { "R1",  Kind::Resistor,  DACP, N1,  2610.0,   0.001, Source::Inferred, "Filter input, inverting leg (includes converter output resistance)" },
    { "R2",  Kind::Resistor,  DACN, P1,  2610.0,   0.001, Source::Inferred, "Filter input, non-inverting leg (includes converter output resistance)" },
    { "R3",  Kind::Resistor,  N1,   UN,  576.0,    0.001, Source::Inferred, "Filter series, inverting leg" },
    { "R4",  Kind::Resistor,  P1,   UP,  576.0,    0.001, Source::Inferred, "Filter series, non-inverting leg" },
    { "R5",  Kind::Resistor,  N1,   F1,  2610.0,   0.001, Source::Inferred, "Filter feedback" },
    { "R6",  Kind::Resistor,  P1,   GND, 2610.0,   0.001, Source::Inferred, "Filter feedback mirror" },
    { "C1",  Kind::Capacitor, N1,   GND, 4.7e-9,   0.01,  Source::Inferred, "Filter shunt, inverting leg, polypropylene" },
    { "C2",  Kind::Capacitor, P1,   GND, 4.7e-9,   0.01,  Source::Inferred, "Filter shunt, non-inverting leg, polypropylene" },
    { "C3",  Kind::Capacitor, UN,   F1,  1.0e-9,   0.01,  Source::Inferred, "Filter integrator, C0G" },
    { "C4",  Kind::Capacitor, UP,   GND, 1.0e-9,   0.01,  Source::Inferred, "Filter integrator mirror, C0G" },

    // Gain stage. Sets +28 dBu maximum output, the top of the published range
    { "R7",  Kind::Resistor,  F1,   S2,  2050.0,   0.001, Source::Inferred, "Gain stage input" },
    { "R8",  Kind::Resistor,  S2,   G2,  10000.0,  0.001, Source::Inferred, "Gain stage feedback" },
    { "C5",  Kind::Capacitor, S2,   G2,  47.0e-12, 0.02,  Source::Inferred, "Gain stage compensation, C0G" },

    // DC servo in place of a coupling capacitor
    { "R9",  Kind::Resistor,  SVO,  S2,  221000.0, 0.01,  Source::Inferred, "Servo injection" },
    { "R10", Kind::Resistor,  G2,   SVP, 100000.0, 0.01,  Source::Inferred, "Servo sense" },
    { "R11", Kind::Resistor,  SVN,  GND, 100000.0, 0.01,  Source::Inferred, "Servo reference" },
    { "C6",  Kind::Capacitor, SVP,  GND, 0.68e-6,  0.02,  Source::Inferred, "Servo integrator, polyester" },
    { "C7",  Kind::Capacitor, SVN,  SVO, 0.68e-6,  0.02,  Source::Inferred, "Servo integrator, polyester" },

    // Precision stepped attenuator. The front panel prints its settings: +12, +18, +22 and +28 dBu,
    // trimmed by -1, -2 and -4 dB. This is the +18 dBu setting, 10 dB below maximum
    { "R12", Kind::Resistor,  G2,   ATT, 684.0,    0.001, Source::Inferred, "Attenuator upper arm" },
    { "R13", Kind::Resistor,  ATT,  GND, 316.0,    0.001, Source::Inferred, "Attenuator lower arm" },

    // Transformerless balanced driver on its own floating supply
    { "R14", Kind::Resistor,  OA,   I3,  4990.0,   0.001, Source::Inferred, "Inverter input" },
    { "R15", Kind::Resistor,  I3,   OB,  4990.0,   0.001, Source::Inferred, "Inverter feedback" },
    { "C8",  Kind::Capacitor, I3,   OB,  22.0e-12, 0.02,  Source::Inferred, "Inverter compensation, C0G" },
    { "R16", Kind::Resistor,  OA,   HOT, 23.5,     0.001, Source::Documented, "Hot build-out: half of the published 47 ohm differential impedance" },
    { "R17", Kind::Resistor,  OB,   COLD,23.5,     0.001, Source::Documented, "Cold build-out: half of the published 47 ohm differential impedance" },
    { "C9",  Kind::Capacitor, HOT,  GND, 100.0e-12,0.05,  Source::Inferred, "Hot RF suppression" },
    { "C10", Kind::Capacitor, COLD, GND, 100.0e-12,0.05,  Source::Inferred, "Cold RF suppression" },

    // The world outside, and the leak between channels
    { "RL",  Kind::Resistor,  HOT,  COLD,10000.0,  0.0,   Source::Stray, "Bridging input of the next device" },
    { "CL",  Kind::Capacitor, HOT,  COLD,1.0e-9,   0.0,   Source::Stray, "Ten metres of balanced cable" },
    { "CX",  Kind::Capacitor, DACX, S2,  0.024e-12,0.0,   Source::Stray, "Board capacitance from the other channel, set inside the published crosstalk limit" },
};

inline constexpr OpAmp opAmps[] =
{
    { "U1", UP,  UN,  F1,  10.0e6, 9.0e6, 1.0e5, 5.0e-9, "Reconstruction filter" },
    { "U2", GND, S2,  G2,  10.0e6, 9.0e6, 1.0e5, 5.0e-9, "Gain stage" },
    { "U3", SVP, SVN, SVO, 3.0e6,  1.3e7, 2.0e5, 18.0e-9,"DC servo, FET input" },
    { "U4", ATT, OA,  OA,  10.0e6, 9.0e6, 1.0e5, 5.0e-9, "Hot output driver" },
    { "U5", GND, I3,  OB,  10.0e6, 9.0e6, 1.0e5, 5.0e-9, "Cold output driver" },
};

inline constexpr int numParts  = (int) (sizeof (parts) / sizeof (parts[0]));
inline constexpr int numOpAmps = (int) (sizeof (opAmps) / sizeof (opAmps[0]));

constexpr int countCaps()
{
    int n = 0;
    for (const auto& p : parts) n += p.kind == Kind::Capacitor ? 1 : 0;
    return n;
}

// Converter core. The hardware's maker describes it only as a proprietary system, so its
// behaviour is matched to published performance and no chip type is claimed.
struct ConverterSpec
{
    double legVolts      = 1.41421356;   // peak volts per leg at 0 dBFS (2 Vrms differential)
    double noiseDb       = -111.6;       // total output noise, 20 Hz - 20 kHz unweighted, re full-scale sine
    double secondDb      = -110.0;       // second harmonic at 0 dBFS
    double thirdDb       = -108.4;       // third harmonic at 0 dBFS
    double jitterSeconds = 18.0e-12;     // published intrinsic jitter limit, RMS
    double loopCornerHz  = 80.0;         // published clock-recovery corner
    double passEdge      = 0.4535;       // digital filter passband edge, fraction of sample rate
    double stopEdge      = 0.5465;       // digital filter stopband edge
    double stopDb        = 110.0;        // digital filter rejection
};
}
