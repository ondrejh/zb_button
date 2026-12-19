#!/usr/bin/env python3
"""Integrate a scope capture of the shunt voltage into charge per event.

Input: CSV with time [s] and voltage [V] columns (first two numeric columns;
header lines and non-numeric rows are skipped). Most scopes export this.

  python3 tools/charge.py capture.csv            # 1 ohm shunt
  python3 tools/charge.py capture.csv -r 1.0 --baseline 0.0002

The baseline (sleep level + scope offset) is the median of the first 10 %
of samples unless --baseline is given; it is subtracted before integrating.
"""
import argparse
import csv
import statistics
import sys


def read_csv(path):
    t, v = [], []
    with open(path, newline="") as f:
        for row in csv.reader(f):
            nums = []
            for cell in row:
                try:
                    nums.append(float(cell))
                except ValueError:
                    continue
            if len(nums) >= 2:
                t.append(nums[0])
                v.append(nums[1])
    return t, v


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("csv")
    ap.add_argument("-r", "--shunt", type=float, default=1.0, help="shunt [ohm], default 1")
    ap.add_argument("--baseline", type=float, help="baseline voltage [V] to subtract")
    ap.add_argument("--threshold", type=float, default=0.2,
                    help="width threshold as fraction of peak, default 0.2")
    args = ap.parse_args()

    t, v = read_csv(args.csv)
    if len(t) < 2:
        sys.exit("no numeric data found")

    base = args.baseline
    if base is None:
        base = statistics.median(v[: max(1, len(v) // 10)])
    i = [(x - base) / args.shunt for x in v]  # current [A]

    q = sum((t[k + 1] - t[k]) * (i[k] + i[k + 1]) / 2 for k in range(len(t) - 1))
    peak = max(i)
    above = [t[k] for k in range(len(t)) if i[k] >= args.threshold * peak]
    width = (above[-1] - above[0]) if above else 0.0
    span = t[-1] - t[0]

    print(f"samples   : {len(t)}  span {span * 1e3:.3f} ms")
    print(f"baseline  : {base * 1e3:.3f} mV  ({base / args.shunt * 1e3:.3f} mA)")
    print(f"peak      : {peak * 1e3:.3f} mA")
    print(f"width     : {width * 1e3:.3f} ms  (>= {args.threshold:.0%} of peak)")
    print(f"charge    : {q * 1e6:.2f} uC")
    if span > 0:
        print(f"mean over capture: {q / span * 1e3:.3f} mA")


if __name__ == "__main__":
    main()
