
import sys

import pandas as pd
import matplotlib.pyplot as plt

if len(sys.argv) != 2:
    print(f"Usage: {sys.argv[0]} offset_drift.csv")
    sys.exit(1)

df = pd.read_csv(sys.argv[1])

df = df[df["saturated"] == 0].copy()

df["elapsed_min"] = df["elapsed_sec"] / 60.0

ranges = ["2mV", "5mV", "10mV", "100mV"]

fig, axes = plt.subplots(
    3, 1,
    figsize=(12, 10),
    sharex=True
)

for vdiv in ranges:

    data = df[df["vdiv"] == vdiv]
    data = data.sort_values("elapsed_sec")

    axes[0].plot(
        data["elapsed_min"],
        data["residual"],
        label=vdiv
    )

    axes[1].plot(
        data["elapsed_min"],
        data["residual_mv"],
        label=vdiv
    )

    axes[2].plot(
        data["elapsed_min"],
        data["stddev"],
        label=vdiv
    )

axes[0].set_ylabel("Offset error [ADC counts]")
axes[1].set_ylabel("Offset error [mV]")
axes[2].set_ylabel("Noise stddev [ADC counts]")

axes[2].set_xlabel("Elapsed time [min]")

axes[0].axhline(0, linestyle="--", alpha=0.5)
axes[1].axhline(0, linestyle="--", alpha=0.5)

for ax in axes:
    ax.grid(True, alpha=0.3)
    ax.legend()

fig.suptitle("Hantek 6254BE - Offset stability")

plt.tight_layout()
plt.savefig("offset_drift.png", dpi=150)
plt.show()

