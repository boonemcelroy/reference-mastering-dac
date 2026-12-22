"""Bench tests for the converter model.

Usage: python3 measure.py <render binary> <output folder>
Needs numpy, scipy and ngspice. Prints each figure beside the published one and writes results.json.
"""
import concurrent.futures as cf
import json
import os
import subprocess
import sys
import tempfile

import numpy as np
from scipy import signal

RENDER, OUT = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
TMP = tempfile.mkdtemp()
DB = lambda x: 20 * np.log10(np.maximum(np.abs(x), 1e-30))


def run(mode, rate, x, tag, word=()):
    a, b = f"{TMP}/{tag}.in", f"{TMP}/{tag}.out"
    np.asarray(x, dtype=np.float64).tofile(a)
    info = subprocess.run([RENDER, mode, str(rate), a, b, *word], check=True, capture_output=True, text=True).stdout
    return np.fromfile(b), info


def stereo(rate, left, right, tag, word=()):
    y, info = run("process", rate, np.column_stack([left, right]).ravel(), tag, word)
    f = info.split()
    return y.reshape(-1, 2), int(f[1]), float(f[3])


def spectrum(y, rate):
    """Power in each bin, normalised so a full-scale sine totals 1."""
    w = signal.windows.kaiser(len(y), 24)
    p = np.abs(np.fft.rfft(y * w)) ** 2 * 2 / np.sum(w ** 2) / len(y) * 2
    return np.fft.rfftfreq(len(y), 1 / rate), p


def residual(y, rate, tones, lo=20, hi=20000):
    f, p = spectrum(y, rate)
    keep = (f >= lo) & (f <= hi)
    for t in tones:
        keep &= abs(f - t) > 14 * rate / len(y)
    return p[keep].sum()


def tone_power(y, rate, hz):
    f, p = spectrum(y, rate)
    return p[abs(f - hz) <= 14 * rate / len(y)].sum()


def distortion(rate, hz=1000.0, level=0.0, seconds=6, word=()):
    n = int(rate * seconds)
    t = np.arange(n) / rate
    x = 10 ** (level / 20) * np.sin(2 * np.pi * hz * t)
    y, _, cpu = stereo(rate, x, x, f"thd{rate}{hz}{level}{word}", word)
    y = y[rate:, 0]
    f, p = spectrum(y, rate)
    harm = {k: 10 * np.log10(tone_power(y, rate, k * hz)) for k in (2, 3, 4, 5) if k * hz < min(20000, rate / 2)}
    return dict(word="24-bit dithered" if word else "full", rate=rate, hz=hz, level=level, cpu=cpu, gain=10 * np.log10(tone_power(y, rate, hz)) - level,
                thdn=10 * np.log10(residual(y, rate, [hz])), harmonics=harm)


def response(rate):
    n = 1 << 17
    x = np.zeros(n)
    reps = 1.0
    x[1000] = 0.5 * reps
    y, latency, _ = stereo(rate, x, np.zeros(n), f"imp{rate}")
    q, _, _ = stereo(rate, np.zeros(n), np.zeros(n), f"sil{rate}")
    # The noise sequence repeats from reset, so subtracting silence leaves the signal alone
    d = y[:, 0] - q[:, 0]
    d = d[1000: 1000 + 16384] / 0.5
    f = np.fft.rfftfreq(16384, 1 / rate)
    h = np.fft.rfft(d)
    peak = int(np.argmax(np.abs(d)))
    return f, DB(h), latency, peak


def spice_ac_and_transient():
    rows = [r.split("\t") for r in subprocess.run([RENDER, "parts"], check=True, capture_output=True, text=True).stdout.splitlines()]
    net = []
    for r in rows:
        if r[1] in "RC":
            net.append(f"{r[1]}{r[0]} {r[2]} {r[3]} {r[4]}")
        else:
            ref, plus, minus, out, gbw, slew, dc = r[0], r[2], r[3], r[4], *map(float, r[5:8])
            wu = 2 * np.pi * gbw
            net += [f"B{ref} 0 s{ref} I={slew / 1e6}*tanh({wu / slew}*(V({plus})-V({minus})))",
                    f"CC{ref} s{ref} 0 1u", f"RC{ref} s{ref} 0 {dc / wu * 1e6}", f"E{ref} {out} 0 s{ref} 0 1"]
    net = "\n".join(net)
    names = {k: i + 1 for i, k in enumerate("DACP DACN DACX P1 N1 UP UN F1 S2 G2 SVP SVN SVO ATT OA I3 OB HOT COLD".split())}
    hot, cold = names["HOT"], names["COLD"]

    def spice(source, control):
        path = f"{TMP}/{abs(hash(control))}.cir"
        with open(path, "w") as fh:
            fh.write(f"output stage\n{source}\n{net}\n.options reltol=1e-7 abstol=1e-15 vntol=1e-10\n.control\nset wr_singlescale\nset numdgt=14\n{control}\n.endc\n.end\n")
        r = subprocess.run(["ngspice", "-b", path], capture_output=True, text=True)
        return r

    fa, ft = f"{TMP}/ac.txt", f"{TMP}/tr.txt"
    r = spice("VP 1 0 DC 0 AC 0.5\nVN 2 0 DC 0 AC 0.5 180\nVX 3 0 0",
              f"ac dec 100 0.01 100k\nwrdata {fa} real(v({hot})-v({cold})) imag(v({hot})-v({cold}))")
    if not os.path.exists(fa):
        raise RuntimeError(r.stdout[-1500:] + r.stderr[-1500:])
    s = np.loadtxt(fa)
    s = s[:, 1] + 1j * s[:, 2]
    ours = [l.split("\t") for l in subprocess.run([RENDER, "ac"], check=True, capture_output=True, text=True).stdout.splitlines()]
    o = np.array([float(r[2]) + 1j * float(r[3]) for r in ours if r[0] == "ac"])
    k = min(len(s), len(o))
    ac_error = np.max(np.abs(s[:k] - o[:k]) / np.abs(s[:k]))
    extra = {r[0]: float(r[1]) for r in ours if r[0] != "ac"}

    # Full-level 10 kHz sine in SPICE and in the plugin's solver at its real internal rate
    rate, hz, dur = 384000, 10000, 0.003
    r = spice(f"VP 1 0 SIN(0 1.41421356 {hz})\nVN 2 0 SIN(0 -1.41421356 {hz})\nVX 3 0 0",
              f"tran {1 / rate / 8} {dur} 0 {1 / rate / 8} uic\nlinearize v({hot}) v({cold})\nwrdata {ft} v({hot})-v({cold})")
    if not os.path.exists(ft):
        raise RuntimeError(r.stdout[-1500:] + r.stderr[-1500:])
    s = np.loadtxt(ft)
    n = int(rate * dur)
    t = np.arange(n) / rate
    ref = np.interp(t, s[:, 0], s[:, 1])
    y, _ = run("circuit", rate, 1.41421356 * np.sin(2 * np.pi * hz * t), "tran")
    a = slice(n // 3, n - 2)
    tran_error = np.sqrt(np.mean((y[a] - ref[a]) ** 2) / np.mean(ref[a] ** 2))
    curve = np.array([[float(r[1]), abs(float(r[2]) + 1j * float(r[3]))] for r in ours if r[0] == "ac"])
    return ac_error, tran_error, extra, curve


def main():
    R = {}
    with cf.ThreadPoolExecutor(4) as pool:
        jobs = {("thd", r, h, l, w): pool.submit(distortion, r, h, l, 6, w)
                for w in ((), ("24",)) for r, h, l in [(48000, 997.0, 0.0), (44100, 997.0, 0.0), (96000, 997.0, 0.0), (192000, 997.0, 0.0), (352800, 997.0, 0.0),
                                (48000, 997.0, -1.0), (48000, 997.0, -20.0), (48000, 997.0, -60.0), (48000, 6007.0, 0.0)]}
        resp = {r: pool.submit(response, r) for r in (44100, 48000, 96000, 192000, 352800)}
        spice = pool.submit(spice_ac_and_transient)
        R["distortion"] = [j.result() for j in jobs.values()]
        curves = {r: j.result() for r, j in resp.items()}
        ac, tr, extra, circuit = spice.result()

    R["spice_ac_error"], R["spice_transient_error"] = float(ac), float(tr)
    R["impedance"] = extra
    R["response"] = {}
    for r, (f, h, latency, peak) in curves.items():
        g = lambda hz: float(np.interp(hz, f, h))
        R["response"][r] = dict(latency=latency, peak=peak, **{f"{k} Hz": g(k) - g(1000) for k in (20, 10000, 20000)},
                                gain_1k=g(1000))

    # At DXD, the whole plugin against the circuit's own response
    f, h = curves[352800][:2]
    grid = np.linspace(1000, 100000, 100)
    ideal = np.interp(np.log(grid), np.log(circuit[:, 0]), DB(circuit[:, 1]))
    diff = (np.interp(grid, f, h) - np.interp(1000, f, h)) - (ideal - ideal[0])
    R["dxd_response_error_db"] = float(np.max(np.abs(diff)))
    R["dxd_response"] = {int(k): float(np.interp(k, f, h) - np.interp(1000, f, h)) for k in (40000, 60000, 100000)}

    rate = 48000
    t = np.arange(rate * 6) / rate
    # Crosstalk: drive left, listen on right
    R["crosstalk"] = {}
    for hz in (1000.0, 10000.0, 20000.0):
        y, _, _ = stereo(rate, np.sin(2 * np.pi * hz * t), 0 * t, f"xt{hz}")
        R["crosstalk"][hz] = float(10 * np.log10(tone_power(y[rate:, 1], rate, hz)))
    # Intermodulation: 19 and 20 kHz
    y, _, _ = stereo(rate, 0.5 * (np.sin(2 * np.pi * 19000 * t) + np.sin(2 * np.pi * 20000 * t)), 0 * t, "imd")
    R["imd_1k"] = float(10 * np.log10(tone_power(y[rate:, 0], rate, 1000)))
    # Low-level linearity: averaged coherently against the known tone
    long = np.arange(rate * 40) / rate
    ref = np.exp(-2j * np.pi * 997 * long)
    for name, word in (("full", ()), ("24", ("24",))):
        q, _, _ = stereo(rate, 0 * long, 0 * long, "linq" + name, word)
        for level in (-120.0, -144.0, -180.0):
            y, lat, _ = stereo(rate, 10 ** (level / 20) * np.sin(2 * np.pi * 997 * long), 0 * long, f"lin{name}{level}", word)
            d = (y - q)[rate:, 0]
            R[f"linearity_{name}_{int(level)}"] = float(DB(2 * np.mean(d * ref[rate:])) - level)
    # Idle noise
    q, _, _ = stereo(rate, 0 * t, 0 * t, "idle")
    R["idle_noise"] = float(10 * np.log10(residual(q[rate:, 0], rate, [])))
    R["dc_after_servo"] = float(DB(np.mean(q[rate:, 0])))

    os.makedirs(OUT, exist_ok=True)
    with open(f"{OUT}/results.json", "w") as fh:
        json.dump(R, fh, indent=1)
    np.savez(f"{OUT}/curves.npz", **{f"f{r}": c[0] for r, c in curves.items()}, **{f"h{r}": c[1] for r, c in curves.items()})
    print(json.dumps(R, indent=1))


main()
