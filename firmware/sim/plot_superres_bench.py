"""Plot sim/results/superres_bench.csv (from build/bench_superres.exe) -> superres_bench.png."""
import csv
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
RES = os.path.join(HERE, "results")
rows = list(csv.DictReader(open(os.path.join(RES, "superres_bench.csv"))))

fig, axs = plt.subplots(1, 2, figsize=(11, 4), sharey=True)
for ax, ratio in zip(axs, ("0", "-6")):
    for sep, col in (("0.20", "#d1495b"), ("0.30", "#2a6fdb"), ("0.45", "#1a9e77")):
        r = [x for x in rows if x["ratio_db"] == ratio and x["sep_m"] == sep]
        ax.plot([float(x["snr_db"]) for x in r], [100 * float(x["p_resolved"]) for x in r], "o-", color=col,
                label=f"{float(sep) * 100:.0f} cm apart")
    if ratio == "0":
        r = [x for x in rows if x["p_false_split"]]
        ax.plot([float(x["snr_db"]) for x in r], [100 * float(x["p_false_split"]) for x in r], "k--",
                label="single drone falsely split")
    ax.axhline(80, color="#999", lw=0.8, ls=":")
    ax.set(xlabel="integrated SNR of each echo (dB)", title=f"second echo {ratio} dB" if ratio != "0" else
           "equal echoes", ylim=(-3, 103))
    ax.grid(alpha=0.3)
    ax.legend(fontsize=8)
axs[0].set_ylabel("% resolved, both ranges within 7.5 cm")
fig.suptitle("HG-1 range super-resolution, 0.6 m range bins (250 MHz chirp): 400 trials per point, random phases",
             fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(RES, "superres_bench.png"), dpi=130)
print("written", os.path.join(RES, "superres_bench.png"))
