# HoloGuard HG-1: range super-resolution (two drones 30 cm apart)

A software-only addition to the DSP chain. It separates two echoes **closer than one range bin**: two drones 30 cm apart when the 250 MHz chirp gives 0.6 m bins. The hardware, bandwidth and FFT chain are unchanged. It is inspired by *Envelope-Symmetric Beat Signal Extrapolation for Two Closely Spaced Targets in FMCW Radar* (B.-S. Kim, S. Kim et al., DGIST, IEEE TAES 2026, [doi:10.1109/taes.2026.3754686](https://doi.org/10.1109/taes.2026.3754686)). That paper reports two objects 30–40 cm apart resolved by a 24 GHz radar with 1 m nominal resolution.

| | |
|---|---|
| Code | [`firmware/dsp/src/superres.cpp`](../firmware/dsp/src/superres.cpp), [`holo/superres.hpp`](../firmware/dsp/include/holo/superres.hpp), stage 6b in [`signal_processor.cpp`](../firmware/dsp/src/signal_processor.cpp) |
| Switch | `RadarConfig::sr` (on by default), `hg1_radard --superres 0/1` |
| Tests | `test_dsp` (mirror law, 30 cm pairs, false splits), `bench_superres` (Monte Carlo), `sim/verify_superres.py` (end to end) |

## When does it matter?

HG-1 separates targets in four dimensions: range, Doppler, azimuth and elevation. Two drones only merge into one plot when they match in **all four** within one cell: 0.6 m in range, about 0.2 m/s in velocity (50 ms CPI), and one beam (5.75° × 11°). Examples:

- a formation or swarm flying in line, one drone behind the other;
- a drone carrying or releasing a payload;
- a drone escorting a decoy.

In those cases the radar sees one target where there are two, and the tracker and threat logic can't react to the second one.

## The idea

After range compression, a single beam and Doppler line of a CPI holds the beat signal of the targets in that cell. In fast time n = 0…N−1, with f in range bins:

  y[n] = a₁ e^{j2πf₁n/N} + a₂ e^{j2πf₂n/N} + noise

When |f₂ − f₁| < 1 bin, the FFT shows one peak. The Hann window that keeps sidelobes low widens it to about 2 bins. But the **envelope** of two tones, |y|² = c₀ + A cos(Ωn − θ), carries their separation in its period, Ω = 2π(f₂ − f₁)/N. The envelope is also mirror-symmetric about each of its peaks and troughs t₀. Precisely:

  y(t₀ − τ) = C · conj(y(t₀ + τ)),  |C| = 1

This holds for any amplitudes and phases. It is proved in `superres.hpp` and checked by `test_dsp` to better than 10⁻³ on noise-free tones. Mirroring the record about extrema near its ends **extrapolates** the signal beyond the measured chirp. That is the paper's envelope-symmetric extrapolation (ESE). It extends the effective observation time, and with it the range resolution.

## What HG-1 does

For every detection with SNR ≥ 15 dB:

1. **Rebuild the unwindowed beat signal of that one plot from the raw ADC cube.** The main chain only keeps Hann-windowed spectra, and ESE needs the true signal.
   - Steer all 288 virtual channels to the plot's (u, v), with calibration and taper.
   - Doppler-filter each TX on its own DDMA line.
   - Remove the plot's range walk across the CPI. At 50 ms a 14 m/s drone moves more than one bin.
   - On the Versal this is one extra AIE-ML pass over the DDR cube for all flagged plots.
2. **Single-target test.** Fit one echo, and fit two echoes. Splitting is considered only if two echoes lower the residual by more than 13 dB of noise power (a GLRT). That is the paper's "extend only when objects are difficult to distinguish".
3. **ESE.** Fit the envelope period, which gives the separation directly. Then mirror the record about the extrema near its ends, up to 2× its length.
4. **Two-target least squares on the measured samples.** It starts from three sources and the best start is refined by pattern search:
   - the ESE separation;
   - the peaks of the extended record;
   - a coarse grid of separations.
5. **Split decision.** All of the following must hold:
   - both echoes are individually detectable (≥ 8 dB);
   - the separation is between 0.12 and 1.4 bins;
   - **the ESE envelope period independently confirms the fitted separation**.

   The last condition is what keeps real targets from being split falsely. Model mismatch, such as rotor modulation or residual range walk, can lower the two-target residual. It does not create a clean two-echo envelope with the same period.
6. Output two plots with the same angle and velocity. Each gets its own range, its share of the SNR/RCS, and the resolved separation (`sr`, `sep` in the JSON stream).

### What we found about ESE

We implemented the extrapolation as the paper's summary describes it: mirror the record, then FFT the longer record. On its own that did **not** separate 30 cm in our Monte Carlo (0 % at all SNRs, `sim/results`).

- **Why:** the reachable extension depends on where the envelope extrema fall, which depends on the echoes' relative phase. It ranges from 1.08× (an extremum mid-record) to 1.8× (an extremum near an edge). The paper quotes 1.7× in one test.
- **Caveat:** the full paper is behind a paywall, and it surely contains details beyond the press summary. So this is not a judgement on their method.
- **What works for HG-1:** ESE's **envelope** is extremely useful in two places:
  - its period is a direct, phase-independent estimate of the separation, which gives a good starting point for the fit;
  - its agreement with the fit is the best guard against false splits we found.

  The precise ranges come from the parametric fit on the measured samples.

## Results

### Monte Carlo (`bench_superres`, 400 trials per point, 0.6 m bins, random echo phases)

A trial counts as resolved when both ranges are within 7.5 cm.

![bench](../firmware/sim/results/superres_bench.png)

| Integrated SNR per echo | 20 dB | 25 dB | 30 dB | 35 dB | 40 dB |
|---|---|---|---|---|---|
| **30 cm**, equal echoes | 23 % | 53 % | **83 %** | **95 %** | 99.5 % |
| 30 cm, second echo −6 dB | 2 % | 25 % | 60 % | 85 % | 97 % |
| 20 cm, equal echoes | 3 % | 28 % | 60 % | 81 % | 92 % |
| 45 cm, equal echoes | 58 % | 91 % | 98.5 % | 100 % | 100 % |
| single drone falsely split | 0 % | 0 % | 0 % | 0 % | 0 % |

The baseline chain resolves none of these. Even at 60 cm (one full bin) the Hann-windowed FFT merges the two peaks.

### End to end (independent raw-ADC simulator, `sim/verify_superres.py`)

Two quadcopters 30 cm apart along the line of sight, at the same azimuth, elevation and velocity (190 m, inbound 6 m/s, with rotor micro-Doppler), plus a lone quadcopter and static clutter. The data runs through the full chain: range/Doppler FFT, DDMA, 512-beam holographic beamforming, CFAR, extraction, super-resolution and tracker. Profile `sim_superres` uses production 0.6 m bins.

![e2e](../firmware/sim/results/superres_ranges.png)

| | Pair resolved | Range RMSE | Measured separation | Lone-drone false splits |
|---|---|---|---|---|
| Super-resolution **off** | 0 / 24 CPIs | – | – | 0 |
| Super-resolution **on** | **24 / 24 CPIs** | **1 cm** | **0.303 ± 0.014 m** (true 0.300) | **0** |

The original long-range scenario (`sim/verify.py`) still passes. Every detection, RMSE and the 6 false plots are identical, with 0 split plots; only the host processing time rose (198 → 248 ms per CPI).

### What SNR does HG-1 have?

Each drone of the simulated pair has about 36 dB integrated SNR at 180–190 m with the 10 ms sim CPI. The production 50 ms CPI adds about 7 dB. For a Phantom-class pair (−17 dBsm) that puts the ≥ 83 % point (30 dB) at roughly **400 m**. With the GaN spotlight (+7.8 dB) it is about **600 m**. Beyond that, 30 cm pairs are reported as one target, as before. Wider pairs (45 cm) resolve at about 5 dB less SNR.

## Cost

- **Compute:** host reference about +25 ms per examined plot (single thread, `sim_superres` cube). Only plots with SNR ≥ 15 dB are examined.
- **On the Versal:**
  - the rebuild in step 1 is one extra streaming pass over the cube on the AIE-ML, about 0.25 GMAC per plot at production size;
  - the fit in steps 2–5 is about 10⁸ flops at N = 8192 samples and runs on the APU.
- **Not done yet:** the AIE kernel for the rebuild hasn't been written.

## Limits

- **Two echoes only.** Three or more echoes in one cell are not modelled; the paper's authors list this as their next step too.
- **Same Doppler line.** The pair must sit on one Doppler line, which it does if both move together. Targets with different velocities are already separated by Doppler.
- **No intra-chirp Doppler correction.** Range–Doppler coupling of the real FMCW chirp (about 3 cm at 6 m/s) is not corrected. It shifts both echoes equally, so the separation is unaffected.
- **Simulation only.** Validated in simulation; needs confirmation on measured data, for example two corner reflectors 30 cm apart in a chamber.
