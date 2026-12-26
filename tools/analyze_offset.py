import sys
import numpy as np
import pandas as pd

if len(sys.argv) != 3:
    sys.exit(
        f"Usage: {sys.argv[0]} "
        "offset.csv offset_coefficients.csv"
    )

input_file = sys.argv[1]
output_file = sys.argv[2]

data = pd.read_csv(input_file)

# Reject potentially saturated acquisitions.

saturated = (
    (data["min"] == 0) |
    (data["max"] == 255)
)

print(f"Total acquisitions:    {len(data)}")
print(f"Rejected acquisitions: {saturated.sum()}")

data = data.loc[~saturated].copy()

print(f"Accepted acquisitions: {len(data)}")

# Collect calibration coefficients.

coefficients = []

groups = data.groupby(["channel", "mode", "vdiv"])

for (channel, mode, vdiv), group in groups:

    stats = group.groupby("position").agg(
        mean=("mean", "mean"),
        repeat_std=("mean", "std"),
        reference=("reference_zero", "mean")
    )

    x = stats.index.to_numpy(dtype=float)
    y = stats["mean"].to_numpy()

    if len(x) < 3:
        print(
            f"CH{channel}, mode={mode}, range={vdiv}: "
            "Insufficient measurement positions"
        )
        continue

    # Linear regression.

    slope, intercept = np.polyfit(x, y, 1)

    predicted = intercept + slope * x
    residual = y - predicted

    reference_error = (
        y - stats["reference"].to_numpy()
    )

    rms_reference = np.sqrt(
        np.mean(reference_error ** 2)
    )

    rms_calibrated = np.sqrt(
        np.mean(residual ** 2)
    )

    max_residual = np.max(np.abs(residual))

    # Human-readable report.

    stats["predicted"] = predicted
    stats["residual"] = residual

    print()
    print(f"CH{channel}, mode={mode}, range={vdiv}")
    print("-" * 60)

    print(stats.to_string(float_format="%.6f"))
    print()

    print(f"Intercept:      {intercept:.9f}")
    print(f"Slope:          {slope:.9f}")
    print(f"Reference RMS:  {rms_reference:.6f}")
    print(f"Calibrated RMS: {rms_calibrated:.6f}")
    print(f"Max residual:   {max_residual:.6f}")

    # Machine-readable calibration record.

    coefficients.append({
        "channel": int(channel),
        "mode": int(mode),
        "vdiv": vdiv,
        "zero_intercept": intercept,
        "zero_slope": slope,
        "position_min": int(x.min()),
        "position_max": int(x.max()),
        "rms_error": rms_calibrated,
        "max_residual": max_residual
    })

# Verify completeness before exporting.

expected_models = 4 * 3 * 12

if len(coefficients) != expected_models:
    sys.exit(
        f"Expected {expected_models} models, "
        f"generated {len(coefficients)}. "
        "Calibration file not written."
    )

# Export calibration coefficients.

result = pd.DataFrame(coefficients)

result.to_csv(
    output_file,
    index=False,
    float_format="%.9f"
)

print()
print("=" * 60)
print(f"Calibration models: {len(result)}")
print(f"Average RMS error:  {result['rms_error'].mean():.6f}")
print(f"Maximum RMS error:  {result['rms_error'].max():.6f}")
print(f"Maximum residual:   {result['max_residual'].max():.6f}")
print(f"Coefficients saved: {output_file}")
