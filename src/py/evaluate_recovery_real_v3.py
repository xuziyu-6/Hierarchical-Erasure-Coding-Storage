import json
import shutil
from pathlib import Path
from itertools import combinations

# =========================
# Paths
# =========================
CHUNKS_PATH = Path("../outputs/memory_chunks_labeled_v2.jsonl")
LAYOUT_PATH = Path("../outputs/storage_layout_v3.jsonl")
STORAGE_ROOT = Path("../storage_nodes_real_v3")
OUT_PATH = Path("../outputs/recovery_report_real_v3.json")

NUM_NODES = 12
K = 8
M = 2
N = K + M
FAILURE_COUNT = 2


# =========================
# GF(256) arithmetic
# primitive polynomial: x^8 + x^4 + x^3 + x^2 + 1  (0x11d)
# =========================
PRIM = 0x11D
GF_EXP = [0] * 512
GF_LOG = [0] * 256


def gf_init_tables():
    x = 1
    for i in range(255):
        GF_EXP[i] = x
        GF_LOG[x] = i
        x <<= 1
        if x & 0x100:
            x ^= PRIM
    for i in range(255, 512):
        GF_EXP[i] = GF_EXP[i - 255]


def gf_add(a: int, b: int) -> int:
    return a ^ b


def gf_sub(a: int, b: int) -> int:
    return a ^ b


def gf_mul(a: int, b: int) -> int:
    if a == 0 or b == 0:
        return 0
    return GF_EXP[GF_LOG[a] + GF_LOG[b]]


def gf_div(a: int, b: int) -> int:
    if b == 0:
        raise ZeroDivisionError("GF division by zero")
    if a == 0:
        return 0
    return GF_EXP[(GF_LOG[a] - GF_LOG[b]) % 255]


def gf_pow(a: int, p: int) -> int:
    if p == 0:
        return 1
    if a == 0:
        return 0
    return GF_EXP[(GF_LOG[a] * p) % 255]


def gf_inv(a: int) -> int:
    if a == 0:
        raise ZeroDivisionError("GF inverse of zero")
    return GF_EXP[255 - GF_LOG[a]]


# =========================
# Matrix ops over GF(256)
# =========================
def mat_identity(n: int):
    out = []
    for i in range(n):
        row = [0] * n
        row[i] = 1
        out.append(row)
    return out


def mat_mul(A, B):
    # A: r x k, B: k x c
    r = len(A)
    k = len(A[0])
    c = len(B[0])
    out = [[0] * c for _ in range(r)]
    for i in range(r):
        for j in range(c):
            s = 0
            for t in range(k):
                s = gf_add(s, gf_mul(A[i][t], B[t][j]))
            out[i][j] = s
    return out


def mat_inv(A):
    n = len(A)
    aug = [row[:] + eye_row[:] for row, eye_row in zip(A, mat_identity(n))]

    for col in range(n):
        pivot = None
        for r in range(col, n):
            if aug[r][col] != 0:
                pivot = r
                break
        if pivot is None:
            raise ValueError("Matrix is singular over GF(256)")

        if pivot != col:
            aug[col], aug[pivot] = aug[pivot], aug[col]

        inv_pivot = gf_inv(aug[col][col])
        for j in range(2 * n):
            aug[col][j] = gf_mul(aug[col][j], inv_pivot)

        for r in range(n):
            if r == col:
                continue
            factor = aug[r][col]
            if factor == 0:
                continue
            for j in range(2 * n):
                aug[r][j] = gf_sub(aug[r][j], gf_mul(factor, aug[col][j]))

    return [row[n:] for row in aug]


# =========================
# Build systematic RS generator matrix G (10 x 8)
# Top 8 rows become identity
# =========================
def build_vandermonde(rows: int, cols: int):
    V = []
    for r in range(rows):
        a = r + 1  # evaluation points: 1..rows
        row = [1]
        for p in range(1, cols):
            row.append(gf_pow(a, p))
        V.append(row)
    return V


def build_generator_matrix(k: int, m: int):
    n = k + m
    V = build_vandermonde(n, k)
    top = V[:k]
    top_inv = mat_inv(top)
    G = mat_mul(V, top_inv)  # n x k, top becomes identity
    return G


# =========================
# File naming helpers
# =========================
def data_block_filename(stripe_id: int, block_idx: int) -> str:
    return f"stripe_{stripe_id}_data_{block_idx}.bin"


def parity_block_filename(stripe_id: int, block_idx: int) -> str:
    return f"stripe_{stripe_id}_parity_{block_idx}.bin"


# =========================
# Load inputs
# =========================
def load_jsonl(path: Path):
    rows = []
    with path.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def load_chunk_bytes_map(path: Path):
    rows = load_jsonl(path)
    mp = {}
    for r in rows:
        chunk_id = r["chunk_id"]
        text = r["text"]
        mp[chunk_id] = text.encode("utf-8")
    return mp


def load_rs_stripes(path: Path):
    rows = load_jsonl(path)
    return [r for r in rows if r["record_type"] == "rs_stripe"]


# =========================
# Encoding
# Each real chunk itself is one RS data shard.
# Within a stripe, all 8 data shards are padded to equal block_size.
# =========================
def pad_to(bs: bytes, size: int) -> bytes:
    if len(bs) > size:
        raise ValueError("Input longer than target size")
    return bs + b"\x00" * (size - len(bs))


def encode_stripe_data_shards(data_shards, G):
    """
    data_shards: list of K bytearrays / bytes of equal length
    return: list of N shards (0..K-1 data, K..K+M-1 parity)
    """
    shard_len = len(data_shards[0])
    out = [bytearray(shard_len) for _ in range(N)]

    # top K rows are identity => data shards copied directly
    for i in range(K):
        out[i][:] = data_shards[i]

    # parity rows
    for row_idx in range(K, N):
        coeffs = G[row_idx]
        row_out = out[row_idx]
        for byte_pos in range(shard_len):
            s = 0
            for j in range(K):
                s = gf_add(s, gf_mul(coeffs[j], data_shards[j][byte_pos]))
            row_out[byte_pos] = s

    return [bytes(x) for x in out]


def materialize_real_rs_storage():
    if STORAGE_ROOT.exists():
        shutil.rmtree(STORAGE_ROOT)
    STORAGE_ROOT.mkdir(parents=True, exist_ok=True)

    chunk_bytes_map = load_chunk_bytes_map(CHUNKS_PATH)
    rs_stripes = load_rs_stripes(LAYOUT_PATH)
    G = build_generator_matrix(K, M)

    for node_id in range(NUM_NODES):
        (STORAGE_ROOT / f"node_{node_id}").mkdir(parents=True, exist_ok=True)

    for rec in rs_stripes:
        stripe_id = rec["stripe_id"]

        real_sizes = []
        data_shards = []

        for blk in rec["data_chunks"]:
            if blk["is_padding"]:
                data_shards.append(b"")
            else:
                raw = chunk_bytes_map[blk["chunk_id"]]
                data_shards.append(raw)
                real_sizes.append(len(raw))

        block_size = max(real_sizes) if real_sizes else 0
        block_size = max(block_size, 1)

        padded_data_shards = []
        for blk, raw in zip(rec["data_chunks"], data_shards):
            if blk["is_padding"]:
                padded_data_shards.append(pad_to(b"", block_size))
            else:
                padded_data_shards.append(pad_to(raw, block_size))

        encoded_shards = encode_stripe_data_shards(padded_data_shards, G)

        # write data shards
        for blk in rec["data_chunks"]:
            node = blk["node"]
            idx = blk["block_idx"]
            path = STORAGE_ROOT / f"node_{node}" / data_block_filename(stripe_id, idx)
            path.write_bytes(encoded_shards[idx])

        # write parity shards
        for p in rec["parity_blocks"]:
            node = p["node"]
            idx = p["block_idx"]
            path = STORAGE_ROOT / f"node_{node}" / parity_block_filename(stripe_id, idx)
            path.write_bytes(encoded_shards[K + idx])


# =========================
# Real RS decode
# =========================
def read_available_shards_for_stripe(rec, failed_nodes):
    """
    Return:
      available_rows: which rows in G are available (0..9)
      available_shards: bytes of those rows
    """
    available_rows = []
    available_shards = []

    # data rows 0..K-1
    for blk in rec["data_chunks"]:
        if blk["node"] in failed_nodes:
            continue
        path = STORAGE_ROOT / f"node_{blk['node']}" / data_block_filename(rec["stripe_id"], blk["block_idx"])
        available_rows.append(blk["block_idx"])
        available_shards.append(path.read_bytes())

    # parity rows K..K+M-1
    for p in rec["parity_blocks"]:
        if p["node"] in failed_nodes:
            continue
        path = STORAGE_ROOT / f"node_{p['node']}" / parity_block_filename(rec["stripe_id"], p["block_idx"])
        available_rows.append(K + p["block_idx"])
        available_shards.append(path.read_bytes())

    return available_rows, available_shards


def recover_original_data_shards(available_rows, available_shards, G):
    """
    Recover the K original data shards from any >= K available shards.
    We use the first K available shards.
    """
    if len(available_rows) < K:
        raise ValueError("Not enough surviving shards to decode")

    selected_rows = available_rows[:K]
    selected_shards = available_shards[:K]

    shard_len = len(selected_shards[0])
    if any(len(s) != shard_len for s in selected_shards):
        raise ValueError("Shard size mismatch inside one stripe")

    A = [G[r] for r in selected_rows]  # K x K
    A_inv = mat_inv(A)

    # data = A_inv * selected_shards
    recovered_data = [bytearray(shard_len) for _ in range(K)]

    for i in range(K):
        coeffs = A_inv[i]
        out = recovered_data[i]
        for byte_pos in range(shard_len):
            s = 0
            for t in range(K):
                s = gf_add(s, gf_mul(coeffs[t], selected_shards[t][byte_pos]))
            out[byte_pos] = s

    return [bytes(x) for x in recovered_data]


# =========================
# Real recovery evaluation
# =========================
def evaluate_failure_real(rs_stripes, chunk_bytes_map, failed_nodes):
    failed_nodes = set(failed_nodes)
    G = build_generator_matrix(K, M)

    total_real_chunks = 0
    recovered_chunks = 0
    lost_chunks = []

    for rec in rs_stripes:
        # 真实读取 surviving shards
        available_rows, available_shards = read_available_shards_for_stripe(rec, failed_nodes)

        # 先按真实块数统计
        real_chunk_ids = [blk["chunk_id"] for blk in rec["data_chunks"] if not blk["is_padding"]]
        total_real_chunks += len(real_chunk_ids)

        try:
            recovered_data_shards = recover_original_data_shards(available_rows, available_shards, G)
        except Exception:
            lost_chunks.extend(real_chunk_ids)
            continue

        # 逐个真实 chunk 做字节级比对
        stripe_all_ok = True
        stripe_lost = []

        for blk in rec["data_chunks"]:
            if blk["is_padding"]:
                continue

            chunk_id = blk["chunk_id"]
            block_idx = blk["block_idx"]
            original = chunk_bytes_map[chunk_id]
            recovered = recovered_data_shards[block_idx][:len(original)]

            if recovered == original:
                recovered_chunks += 1
            else:
                stripe_all_ok = False
                stripe_lost.append(chunk_id)

        if not stripe_all_ok:
            lost_chunks.extend(stripe_lost)

    recovery_rate = (recovered_chunks / total_real_chunks * 100.0) if total_real_chunks else 0.0

    return {
        "failed_nodes": sorted(list(failed_nodes)),
        "total_real_chunks": total_real_chunks,
        "recovered_chunks": recovered_chunks,
        "lost_chunks_count": len(lost_chunks),
        "recovery_rate": recovery_rate,
        "lost_chunks_sample": lost_chunks[:10],
    }


def main():
    gf_init_tables()

    # 1) 真正编码并落盘
    materialize_real_rs_storage()

    # 2) 真正读 shard、真正解码、真正比对
    chunk_bytes_map = load_chunk_bytes_map(CHUNKS_PATH)
    rs_stripes = load_rs_stripes(LAYOUT_PATH)

    all_results = []
    for failed_nodes in combinations(range(NUM_NODES), FAILURE_COUNT):
        result = evaluate_failure_real(rs_stripes, chunk_bytes_map, failed_nodes)
        all_results.append(result)

    worst = min(all_results, key=lambda x: x["recovery_rate"])
    all_ok = all(r["recovery_rate"] == 100.0 for r in all_results)

    summary = {
        "mode": "real_byte_level_rs_decode",
        "num_nodes": NUM_NODES,
        "failure_count": FAILURE_COUNT,
        "num_cases": len(all_results),
        "all_cases_100_percent": all_ok,
        "worst_case": worst,
    }

    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    with OUT_PATH.open("w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=2)

    print("Done.")
    print(f"Checked cases = {len(all_results)}")
    print(f"All 100% = {all_ok}")
    print(f"Worst case = {worst['failed_nodes']}, recovery = {worst['recovery_rate']:.2f}%")
    print(f"Saved to: {OUT_PATH.resolve()}")


if __name__ == "__main__":
    main()
