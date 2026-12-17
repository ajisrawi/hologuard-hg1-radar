// HoloGuard HG-1 -- range super-resolution (see holo/superres.hpp).
#include "holo/superres.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace holo {

namespace {

constexpr double kTwoPi = 2.0 * kPi;

double energy(const std::vector<cd>& y) {
    double e = 0;
    for (const cd& v : y) e += std::norm(v);
    return e;
}

// residual of the single-tone LS fit at frequency f (bins)
double resid1(const std::vector<cd>& y, double f, cd* amp = nullptr) {
    const int N = int(y.size());
    const double w = kTwoPi * f / N;
    cd acc = 0;
    for (int n = 0; n < N; ++n) acc += y[n] * std::polar(1.0, -w * n);
    if (amp) *amp = acc / double(N);
    return energy(y) - std::norm(acc) / N;
}

// residual of the two-tone LS fit at (fa, fb) bins; closed-form 2x2 normal equations
double resid2(const std::vector<cd>& y, double fa, double fb, cd amp[2] = nullptr) {
    const int N = int(y.size());
    const double wa = kTwoPi * fa / N, wb = kTwoPi * fb / N;
    cd ba = 0, bb = 0, g = 0;                       // e_a^H y, e_b^H y, e_a^H e_b
    for (int n = 0; n < N; ++n) {
        const cd ea = std::polar(1.0, wa * n), eb = std::polar(1.0, wb * n);
        ba += std::conj(ea) * y[n];
        bb += std::conj(eb) * y[n];
        g += std::conj(ea) * eb;
    }
    const double det = double(N) * N - std::norm(g);
    if (det < 1e-9 * N * N) {               // coincident frequencies: one tone, shared equally
        cd a;
        const double r = resid1(y, 0.5 * (fa + fb), &a);
        if (amp) { amp[0] = 0.5 * a; amp[1] = 0.5 * a; }
        return r;
    }
    const cd a1 = (double(N) * ba - g * bb) / det;
    const cd a2 = (double(N) * bb - std::conj(g) * ba) / det;
    if (amp) { amp[0] = a1; amp[1] = a2; }
    return energy(y) - std::real(std::conj(ba) * a1 + std::conj(bb) * a2);
}

double fit_single(const std::vector<cd>& y, double f0) {
    double best = f0, rb = resid1(y, f0);
    for (int i = -40; i <= 40; ++i) {
        const double f = f0 + i / 40.0;
        const double r = resid1(y, f);
        if (r < rb) { rb = r; best = f; }
    }
    for (double step = 0.0125; step > 1e-4; step *= 0.5)
        for (double s : {-step, step}) {
            const double r = resid1(y, best + s);
            if (r < rb) { rb = r; best += s; }
        }
    return best;
}

// largest local maxima of |DFT(x)|^2 on a fine grid within [-span, span] bins of the record
std::vector<double> dft_peaks(const std::vector<cd>& x, int n_measured, double span, int npk) {
    const int L = int(x.size()), K = 321;
    std::vector<double> f(K), p(K);
    for (int k = 0; k < K; ++k) {
        f[k] = -span + 2.0 * span * k / (K - 1);              // measured-record bins
        const double w = kTwoPi * f[k] / n_measured;
        cd acc = 0;
        for (int n = 0; n < L; ++n) acc += x[n] * std::polar(1.0, -w * n);
        p[k] = std::norm(acc);
    }
    std::vector<int> idx;
    for (int k = 1; k + 1 < K; ++k)
        if (p[k] >= p[k - 1] && p[k] > p[k + 1]) idx.push_back(k);
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return p[a] > p[b]; });
    std::vector<double> out;
    for (int i = 0; i < int(idx.size()) && i < npk; ++i)
        if (p[idx[i]] > 0.02 * p[idx[0]]) out.push_back(f[idx[i]]);
    return out;
}

}  // namespace

EseResult ese_extrapolate(const std::vector<cd>& yb, double max_factor, double min_sep, double max_sep) {
    const int N = int(yb.size());
    EseResult r;
    // envelope model e[n] = c0 + c1 cos(Om n) + c2 sin(Om n): grid search on Om (separation)
    std::vector<double> e(N);
    for (int n = 0; n < N; ++n) e[n] = std::norm(yb[n]);
    double best_res = 1e300, Om = 0, th = 0;
    for (int i = 0; i < 300; ++i) {
        const double sep = min_sep + (max_sep - min_sep) * i / 299.0;
        const double om = kTwoPi * sep / N;
        double A[3][3] = {}, b[3] = {};
        for (int n = 0; n < N; ++n) {
            const double v[3] = {1.0, std::cos(om * n), std::sin(om * n)};
            for (int a = 0; a < 3; ++a) {
                b[a] += v[a] * e[n];
                for (int c = 0; c < 3; ++c) A[a][c] += v[a] * v[c];
            }
        }
        // 3x3 solve (Cramer)
        auto det3 = [](double M[3][3]) {
            return M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) -
                   M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
                   M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
        };
        const double D = det3(A);
        if (std::fabs(D) < 1e-12) continue;
        double c[3];
        for (int k = 0; k < 3; ++k) {
            double M[3][3];
            for (int a = 0; a < 3; ++a)
                for (int cc = 0; cc < 3; ++cc) M[a][cc] = (cc == k) ? b[a] : A[a][cc];
            c[k] = det3(M) / D;
        }
        double res = 0;
        for (int n = 0; n < N; ++n) {
            const double d = e[n] - (c[0] + c[1] * std::cos(om * n) + c[2] * std::sin(om * n));
            res += d * d;
        }
        if (res < best_res) { best_res = res; Om = om; th = std::atan2(c[2], c[1]); }
    }
    r.sep_bins = Om * N / kTwoPi;
    {
        double m = 0, v = 0;
        for (double x : e) m += x;
        m /= N;
        for (double x : e) v += (x - m) * (x - m);
        r.r2 = v > 0 ? 1.0 - best_res / v : 0.0;
    }

    // mirror the record about envelope extrema: y(2 t0 - b) = C conj(y(b))
    std::map<int, cd> rec;
    for (int n = 0; n < N; ++n) rec[n] = yb[n];
    int lo = 0, hi = N - 1;
    const int target = int(std::lround(max_factor * N));
    for (int it = 0; it < 8 && hi - lo + 1 < target && Om > 0; ++it) {
        std::vector<double> ext;
        for (int k = -40; k <= 40; ++k) {
            const double t = (th + k * kPi) / Om;
            if (t > lo + 2 && t < hi - 2) ext.push_back(t);
        }
        if (ext.empty()) break;
        bool grew = false;
        for (int side = 0; side < 2 && hi - lo + 1 < target; ++side) {
            const double t0 = std::round(2.0 * (side == 0 ? *std::max_element(ext.begin(), ext.end())
                                                          : *std::min_element(ext.begin(), ext.end()))) / 2.0;
            cd S = 0;   // C from all mirrored pairs inside the current record
            for (int b = int(std::ceil(t0)); b <= hi; ++b) {
                const int a = int(std::lround(2.0 * t0 - b));
                if (a >= lo && a <= hi) S += rec[a] * rec[b];
            }
            if (std::abs(S) == 0.0) continue;
            const cd C = S / std::abs(S);
            if (side == 0) {
                const int new_hi = std::min(int(std::lround(2.0 * t0)) - lo, lo + target - 1);
                for (int b = hi + 1; b <= new_hi; ++b) rec[b] = C * std::conj(rec[int(std::lround(2.0 * t0)) - b]);
                if (new_hi > hi) { hi = new_hi; grew = true; }
            } else {
                const int new_lo = std::max(int(std::lround(2.0 * t0)) - hi, hi - target + 1);
                for (int a = lo - 1; a >= new_lo; --a) rec[a] = C * std::conj(rec[int(std::lround(2.0 * t0)) - a]);
                if (new_lo < lo) { lo = new_lo; grew = true; }
            }
        }
        if (!grew) break;
    }
    r.start = lo;
    for (int i = lo; i <= hi; ++i) r.ext.push_back(rec[i]);
    r.factor = double(hi - lo + 1) / N;
    return r;
}

PairResult resolve_pair(const std::vector<cd>& y, double f_hint, double noise_var, const SuperResParams& p) {
    const int N = int(y.size());
    PairResult out;
    out.f_single = fit_single(y, f_hint);
    const double R1 = resid1(y, out.f_single);

    // ESE on the record demodulated to the single-target frequency
    std::vector<cd> yb(N);
    for (int n = 0; n < N; ++n) yb[n] = y[n] * std::polar(1.0, -kTwoPi * out.f_single * n / N);
    const EseResult ese = ese_extrapolate(yb, p.ese_max_factor, p.min_sep_bins, p.max_sep_bins);
    out.ese_sep_bins = ese.sep_bins;
    out.ese_factor = ese.factor;
    out.ese_r2 = ese.r2;

    // candidate starts for the two-target fit
    std::vector<std::pair<double, double>> cand;
    const double fs = out.f_single;
    cand.push_back({fs - ese.sep_bins / 2, fs + ese.sep_bins / 2});
    {   // peaks of the extended record (frequencies relative to fs, in measured-record bins;
        // |DFT| does not depend on the record's start index)
        const auto pk = dft_peaks(ese.ext, N, 2.0, 2);
        if (pk.size() == 2) cand.push_back({fs + std::min(pk[0], pk[1]), fs + std::max(pk[0], pk[1])});
    }
    for (double sep = 0.15; sep < p.max_sep_bins + 0.05; sep += 0.1)
        for (double c : {-0.15, 0.0, 0.15}) cand.push_back({fs + c - sep / 2, fs + c + sep / 2});

    double fa = 0, fb = 0, R2 = 1e300;
    for (const auto& c : cand) {
        const double r = resid2(y, c.first, c.second);
        if (r < R2) { R2 = r; fa = c.first; fb = c.second; }
    }
    // pattern-search refinement of (fa, fb)
    for (double step = 0.1; step > 2e-4;) {
        bool moved = false;
        const double d[6][2] = {{step, 0}, {-step, 0}, {0, step}, {0, -step}, {step, step}, {-step, -step}};
        for (const auto& dd : d) {
            const double r = resid2(y, fa + dd[0], fb + dd[1]);
            if (r < R2) { R2 = r; fa += dd[0]; fb += dd[1]; moved = true; }
        }
        if (!moved) step *= 0.5;
    }
    if (fa > fb) std::swap(fa, fb);
    cd amp[2];
    resid2(y, fa, fb, amp);
    out.f[0] = fa; out.f[1] = fb;
    out.amp[0] = amp[0]; out.amp[1] = amp[1];
    out.glrt_db = 10.0 * std::log10(std::max((R1 - R2) / noise_var, 1e-9));
    for (int i = 0; i < 2; ++i)
        out.comp_snr_db[i] = 10.0 * std::log10(std::max(std::norm(amp[i]) * N / noise_var, 1e-12));
    // Split only if (a) two echoes explain the data far better than one, (b) both are detectable,
    // (c) the separation is sub-bin, and (d) the envelope period (ESE) independently confirms the
    // fitted separation -- model mismatch (rotor modulation, residual range walk) can lower the
    // two-target residual, but it does not produce a clean two-echo envelope of the same period.
    out.split = out.glrt_db > p.glrt_db && std::min(out.comp_snr_db[0], out.comp_snr_db[1]) > p.min_comp_snr_db &&
                (fb - fa) > p.min_sep_bins && (fb - fa) < p.max_sep_bins &&
                std::fabs((fb - fa) - out.ese_sep_bins) < p.ese_consistency_bins + p.ese_consistency_rel * (fb - fa);
    return out;
}

}  // namespace holo
