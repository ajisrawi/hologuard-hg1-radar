// HoloGuard HG-1 -- range super-resolution of two echoes inside one range bin.
//
// Model (one beam, one Doppler line, fast time n = 0..N-1, f in range bins):
//     y[n] = a1 e^{j2pi f1 n/N} + a2 e^{j2pi f2 n/N} + w[n]
// 1. single-target fit; GLRT against the two-target fit decides whether to split
//    (extend "only when objects are difficult to distinguish").
// 2. envelope-symmetric extrapolation (ESE, Kim et al., IEEE TAES 2026): the envelope
//    |y|^2 = c0 + A cos(Omega n - theta) of two tones is mirror-symmetric about every
//    extremum t0, where y(t0 - tau) = C conj(y(t0 + tau)), |C| = 1. Mirroring about the
//    extrema extends the record (up to ese_max_factor) and gives the separation
//    Omega N / 2pi directly.
// 3. two-target least squares on the MEASURED record, started from the ESE separation,
//    the peaks of the extended record and a coarse separation grid; the best start is
//    refined by pattern search. The fit, not the extrapolated samples, sets the ranges.
#pragma once
#include <complex>
#include <vector>

#include "config.hpp"

namespace holo {

using cd = std::complex<double>;

struct PairResult {
    bool split = false;
    double f_single = 0;                 // single-target fit (bins)
    double f[2] = {0, 0};                // two-target fit (bins), f[0] < f[1]
    cd amp[2];
    double glrt_db = -99;                // (R1 - R2) / noise power, dB
    double comp_snr_db[2] = {-99, -99};  // integrated SNR of each resolved echo
    double ese_sep_bins = 0;             // separation from the envelope period
    double ese_factor = 1;               // extended / measured record length
    double ese_r2 = 0;                   // fraction of envelope variance explained by c0 + A cos(Om n - th)
};

// noise_var: noise power per sample of y. f_hint: detection bin (fractional) of the plot.
PairResult resolve_pair(const std::vector<cd>& y, double f_hint, double noise_var, const SuperResParams& p);

// Building blocks, exposed for the unit tests.
struct EseResult {
    std::vector<cd> ext;                 // extended record; ext[i] is sample (start + i)
    int start = 0;
    double sep_bins = 0;
    double factor = 1;
    double r2 = 0;                       // envelope-model fit quality (1 = clean two-echo envelope)
};
EseResult ese_extrapolate(const std::vector<cd>& yb, double max_factor, double min_sep, double max_sep);

}  // namespace holo
