import sys
import numpy as np
import matplotlib.pyplot as plt

filename = sys.argv[1] if len(sys.argv) > 1 else "capture.csv"

data = np.genfromtxt(
    filename,
    delimiter=",",
    names=True
)

time_ms = data["time_ns"] / 1e6

for channel in data.dtype.names[1:]:
    plt.plot(
        time_ms,
        data[channel],
        label=channel,
        linewidth=1
    )

plt.xlabel("Time (ms)")
plt.ylabel("ADC code")
plt.title("Hantek 6254BE")
plt.grid(True)
plt.legend()
plt.tight_layout()
plt.show()
