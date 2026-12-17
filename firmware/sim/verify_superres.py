"""Score range super-resolution end to end: two quadcopters 30 cm apart (same angle, same
velocity) and a lone quadcopter, run through hg1_radard with super-resolution OFF and ON.

    python firmware/sim/gen_scenario.py --profile superres
    firmware/build/hg1_radard --profile superres --superres 0 --input sim/out_superres/scenario.iq --out sim/out_superres/off
    firmware/build/hg1_radard --profile superres --superres 1 --input sim/out_superres/scenario.iq --out sim/out_superres/on
    python firmware/sim/verify_superres.py
Writes sim/results/superres_verification.json and superres_ranges.png. Exit 1 on failure.
"""
import json
import os
import sys

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out_superres")
RES = os.path.join(HERE, "results")
TOL = 0.075                      # each resolved range within 7.5 cm
T_MID = 63.5 * 80e-6             # radar measures at the CPI centre: (128 - 1) / 2 chirps x 80 us

truth = json.load(open(os.path.join(OUT, "truth.json")))["frames"]


def near(p, d, dr=2.0):
    return (abs(p["r"] - d["rc"]) < dr and abs(p["vr"] - d["vr"]) < 2.0 and abs(p["az"] - d["az"]) < 3.0
            and abs(p["el"] - d["el"]) < 3.0)


def score(mode):
    frames = [json.loads(l) for l in open(os.path.join(OUT, mode, "radard_output.jsonl"))]
    rows, errs, seps, false_split, solo_seen = [], [], [], 0, 0
    for f, fr in enumerate(frames):
        t = {d["name"]: dict(d, rc=d["r"] + d["vr"] * T_MID) for d in truth[f]}
        a, b = t["pairA"], t["pairB"]
        mid = dict(a, rc=0.5 * (a["rc"] + b["rc"]))
        pp = sorted([p for p in fr["plots"] if near(p, mid)], key=lambda p: p["r"])
        tr = sorted([a["rc"], b["rc"]])
        ok = len(pp) == 2 and all(abs(p["r"] - r) < TOL for p, r in zip(pp, tr))
        if len(pp) == 2:
            errs += [p["r"] - r for p, r in zip(pp, tr)]
            seps.append(pp[1]["r"] - pp[0]["r"])
        rows.append({"frame": f, "n_plots": len(pp), "ranges": [round(p["r"], 3) for p in pp],
                     "truth": [round(r, 3) for r in tr], "resolved": ok})
        sp = [p for p in fr["plots"] if near(p, t["solo"])]
        solo_seen += len(sp) >= 1
        false_split += len(sp) >= 2
    n = len(frames)
    return {
        "frames": n,
        "pair_resolved_frames": int(sum(r["resolved"] for r in rows)),
        "pair_resolved_pct": round(100.0 * sum(r["resolved"] for r in rows) / n, 1),
        "pair_two_plot_frames": int(sum(r["n_plots"] == 2 for r in rows)),
        "pair_range_rmse_m": round(float(np.sqrt(np.mean(np.square(errs)))), 3) if errs else None,
        "pair_sep_mean_m": round(float(np.mean(seps)), 3) if seps else None,
        "pair_sep_std_m": round(float(np.std(seps)), 3) if seps else None,
        "solo_detected_frames": int(solo_seen),
        "solo_false_splits": int(false_split),
        "mean_proc_ms": round(float(np.mean([fr["proc_ms"] for fr in frames])), 1),
        "per_frame": rows,
    }


if __name__ == "__main__":
    os.makedirs(RES, exist_ok=True)
    res = {"true_separation_m": 0.30, "range_bin_m": 0.6, "tolerance_m": TOL,
           "off": score("off"), "on": score("on")}
    on, off = res["on"], res["off"]
    # super-resolution must resolve the pair, never split the lone drone, and lose no detection
    # the normal chain makes (the lone drone's body line is missed in some CPIs by the main
    # chain itself -- rotor flashes are detected instead -- identically with super-res off)
    res["pass"] = bool(on["pair_resolved_pct"] >= 80 and on["solo_false_splits"] == 0 and
                       on["solo_detected_frames"] >= off["solo_detected_frames"])
    json.dump(res, open(os.path.join(RES, "superres_verification.json"), "w"), indent=1)
    for m in ("off", "on"):
        s = res[m]
        print(f"super-res {m:3s}: pair resolved in {s['pair_resolved_frames']}/{s['frames']} frames "
              f"({s['pair_resolved_pct']}%), range RMSE {s['pair_range_rmse_m']} m, separation "
              f"{s['pair_sep_mean_m']} +- {s['pair_sep_std_m']} m, lone drone false splits "
              f"{s['solo_false_splits']}/{s['solo_detected_frames']}, {s['mean_proc_ms']} ms/CPI")

    fig, ax = plt.subplots(1, 2, figsize=(11, 4), sharey=True)
    for k, m in enumerate(("off", "on")):
        s = res[m]
        for r in s["per_frame"]:
            ax[k].plot([r["frame"]] * 2, r["truth"], "_", color="#999", ms=14, mew=2)
            ax[k].plot([r["frame"]] * len(r["ranges"]), r["ranges"], "o", ms=4,
                       color="#1a9e77" if r["resolved"] else "#d1495b")
        ax[k].set(xlabel="frame (100 ms)", title=f"super-resolution {m.upper()}: "
                  f"{s['pair_resolved_frames']}/{s['frames']} frames resolved")
        ax[k].grid(alpha=0.3)
    ax[0].set_ylabel("range of the drone pair (m)")
    fig.suptitle("Two quadcopters 30 cm apart, same angle and velocity, 0.6 m range bins "
                 "(grey: truth, green: both within 7.5 cm, red: not resolved)", fontsize=9)
    fig.tight_layout()
    fig.savefig(os.path.join(RES, "superres_ranges.png"), dpi=130)
    print("PASS" if res["pass"] else "FAIL")
    sys.exit(0 if res["pass"] else 1)
