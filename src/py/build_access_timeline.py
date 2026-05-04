import csv
from collections import defaultdict
from pathlib import Path

IN_PATH = Path("/mnt/c/Users/leo/LoCoMo/outputs/benchmark/access_log.csv")
OUT_PATH = Path("../outputs/access_timeline.txt")


def main():
    timeline = defaultdict(list)

    with IN_PATH.open("r", encoding="utf-8") as f:
        reader = csv.DictReader(f)

        for row in reader:
            # 用 query_timestamp 作为时间轴
            t = int(row["query_timestamp"])

            chunk_id = f"{row['accessed_conv_id']}_{row['accessed_chunk_id']}"
            timeline[t].append(chunk_id)

    times = sorted(timeline.keys())

    with OUT_PATH.open("w", encoding="utf-8") as f:
        for t in times:
            chunks = timeline[t]
            line = f"t={t} count={len(chunks)} chunks={chunks}\n"
            f.write(line)

    print("Done.")
    print(f"time steps = {len(times)}")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()