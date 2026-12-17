// Monte Carlo of the range super-resolution (holo/superres.cpp) on two noisy echoes.
// Prints CSV: ratio_db,sep_m,snr_db,p_resolved,p_false_split  (0.6 m range bins, N = 256,
// 400 trials per point, random echo phases; resolved = both ranges within 7.5 cm).
//   build\bench_superres.exe > sim\results\superres_bench.csv
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "holo/superres.hpp"

using namespace holo;

int main() {
    const int N = 256, T = 400;
    const double bin = 0.6, tol = 0.075;
    SuperResParams p;
    std::mt19937 g(2026);
    std::normal_distribution<double> nd(0.0, std::sqrt(0.5));
    std::uniform_real_distribution<double> ph(0.0, 2 * kPi), jit(-0.5, 0.5);
    auto noisy = [&](const std::vector<double>& f, const std::vector<double>& a) {
        std::vector<cd> y(N);
        for (int n = 0; n < N; ++n) y[n] = cd(nd(g), nd(g));
        for (size_t i = 0; i < f.size(); ++i) {
            const double p0 = ph(g);
            for (int n = 0; n < N; ++n) y[n] += std::polar(a[i], 2 * kPi * f[i] * n / N + p0);
        }
        return y;
    };
    std::printf("ratio_db,sep_m,snr_db,p_resolved,p_false_split\n");
    for (double ratio : {0.0, -6.0})
        for (double sep : {0.20, 0.30, 0.45})
            for (double snr : {15.0, 20.0, 25.0, 30.0, 35.0, 40.0}) {
                const double a1 = std::sqrt(std::pow(10.0, snr / 10) / N), a2 = a1 * std::pow(10.0, ratio / 20);
                int ok = 0, fs = 0;
                for (int t = 0; t < T; ++t) {
                    const double fc = 80.0 + jit(g), f1 = fc - sep / bin / 2, f2 = fc + sep / bin / 2;
                    const PairResult r = resolve_pair(noisy({f1, f2}, {a1, a2}), std::round(fc), 1.0, p);
                    ok += r.split && std::fabs(r.f[0] - f1) * bin < tol && std::fabs(r.f[1] - f2) * bin < tol;
                    if (ratio == 0.0 && sep == 0.30)   // single-target false splits at the same SNR
                        fs += resolve_pair(noisy({fc}, {a1}), std::round(fc), 1.0, p).split;
                }
                std::printf("%.0f,%.2f,%.0f,%.3f,%s\n", ratio, sep, snr, double(ok) / T,
                            (ratio == 0.0 && sep == 0.30) ? std::to_string(double(fs) / T).c_str() : "");
                std::fflush(stdout);
            }
    return 0;
}
