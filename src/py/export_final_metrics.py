import json
from pathlib import Path

BASE_DIR = Path("../outputs")

STORAGE_PATH = BASE_DIR / "storage_overhead_report_v2.json"
RW_PATH = BASE_DIR / "rw_cost_report_v2.json"
RECOVERY_PATH = BASE_DIR / "recovery_report_real_v3.json"
SIMGRID_PATH = BASE_DIR / "simgrid_run_report.json"
OUT_PATH = BASE_DIR / "final_metrics_report.json"


def load_json(path: Path):
    if not path.exists():
        return None
    with path.open("r", encoding="utf-8") as f:
        return json.load(f)


def main():
    storage = load_json(STORAGE_PATH)
    rw = load_json(RW_PATH)
    recovery = load_json(RECOVERY_PATH)
    simgrid = load_json(SIMGRID_PATH)

    report = {
        "scheme": "v3 (RS durable layer + hot cache)",
        "metrics": {},
        "notes": {
            "storage_overhead_source": str(STORAGE_PATH.name),
            "rw_overhead_source": str(RW_PATH.name),
            "recovery_source": str(RECOVERY_PATH.name),
            "simgrid_source": str(SIMGRID_PATH.name),
        }
    }

    # 1. 存储开销
    if storage is not None:
        report["metrics"]["storage_overhead_percent"] = storage.get("storage_overhead_percent")
        report["metrics"]["raw_bytes"] = storage.get("raw_bytes")
        report["metrics"]["stored_bytes_estimated"] = storage.get("stored_bytes_estimated")

    # 2. 读写性能损耗
    if rw is not None:
        report["metrics"]["write_overhead_percent"] = rw.get("write_overhead_percent")
        report["metrics"]["read_overhead_percent"] = rw.get("read_overhead_percent")
        report["metrics"]["baseline_write_cost"] = rw.get("baseline_write_cost")
        report["metrics"]["scheme_write_cost"] = rw.get("scheme_write_cost")
        report["metrics"]["baseline_read_cost"] = rw.get("baseline_read_cost")
        report["metrics"]["scheme_read_cost"] = rw.get("scheme_read_cost")

    # 3. 恢复率
    if recovery is not None:
        worst_case = recovery.get("worst_case", {})
        report["metrics"]["all_cases_100_percent"] = recovery.get("all_cases_100_percent")
        report["metrics"]["recovery_num_cases"] = recovery.get("num_cases")
        report["metrics"]["worst_case_failed_nodes"] = worst_case.get("failed_nodes")
        report["metrics"]["worst_case_recovery_rate"] = worst_case.get("recovery_rate")

    # 4. SimGrid 系统级读行为
    if simgrid is not None:
        before = simgrid.get("before_failure", {})
        after = simgrid.get("after_failure", {})

        report["metrics"]["simgrid_before_avg_latency"] = before.get("avg_latency")
        report["metrics"]["simgrid_after_avg_latency"] = after.get("avg_latency")
        report["metrics"]["simgrid_before_direct_reads"] = before.get("rs_direct_reads")
        report["metrics"]["simgrid_after_direct_reads"] = after.get("rs_direct_reads")
        report["metrics"]["simgrid_after_reconstruct_reads"] = after.get("rs_reconstruct_reads")
        report["metrics"]["simgrid_after_failed_reads"] = after.get("failed_requests")

        # 系统运行视角下的“读延迟增幅”
        before_lat = before.get("avg_latency")
        after_lat = after.get("avg_latency")
        if before_lat is not None and after_lat is not None and before_lat > 0:
            report["metrics"]["simgrid_read_latency_increase_percent"] = (
                (after_lat - before_lat) / before_lat * 100.0
            )

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)

    print("Done.")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()