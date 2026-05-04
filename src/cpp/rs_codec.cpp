#include "rs_codec.h"

#include <stdexcept>
#include <vector>

namespace rs {

namespace {

static constexpr int PRIM = 0x11D;
static int GF_EXP[512];
static int GF_LOG[256];
static bool TABLE_READY = false;

int gf_add(int a, int b)
{
  return a ^ b;
}

int gf_sub(int a, int b)
{
  return a ^ b;
}

int gf_mul(int a, int b)
{
  if (a == 0 || b == 0)
    return 0;
  return GF_EXP[GF_LOG[a] + GF_LOG[b]];
}

int gf_div(int a, int b)
{
  if (b == 0)
    throw std::runtime_error("GF division by zero");
  if (a == 0)
    return 0;
  int idx = GF_LOG[a] - GF_LOG[b];
  if (idx < 0)
    idx += 255;
  return GF_EXP[idx];
}

int gf_pow(int a, int p)
{
  if (p == 0)
    return 1;
  if (a == 0)
    return 0;
  return GF_EXP[(GF_LOG[a] * p) % 255];
}

int gf_inv(int a)
{
  if (a == 0)
    throw std::runtime_error("GF inverse of zero");
  return GF_EXP[255 - GF_LOG[a]];
}

using Matrix = std::vector<std::vector<int>>;

Matrix mat_identity(int n)
{
  Matrix out(n, std::vector<int>(n, 0));
  for (int i = 0; i < n; ++i)
    out[i][i] = 1;
  return out;
}

Matrix mat_mul(const Matrix& A, const Matrix& B)
{
  int r = static_cast<int>(A.size());
  int k = static_cast<int>(A[0].size());
  int c = static_cast<int>(B[0].size());

  Matrix out(r, std::vector<int>(c, 0));

  for (int i = 0; i < r; ++i) {
    for (int j = 0; j < c; ++j) {
      int s = 0;
      for (int t = 0; t < k; ++t)
        s = gf_add(s, gf_mul(A[i][t], B[t][j]));
      out[i][j] = s;
    }
  }
  return out;
}

Matrix mat_inv(const Matrix& A)
{
  int n = static_cast<int>(A.size());
  Matrix aug(n, std::vector<int>(2 * n, 0));

  for (int i = 0; i < n; ++i) {
    for (int j = 0; j < n; ++j)
      aug[i][j] = A[i][j];
    aug[i][n + i] = 1;
  }

  for (int col = 0; col < n; ++col) {
    int pivot = -1;
    for (int r = col; r < n; ++r) {
      if (aug[r][col] != 0) {
        pivot = r;
        break;
      }
    }
    if (pivot == -1)
      throw std::runtime_error("Matrix is singular over GF(256)");

    if (pivot != col)
      std::swap(aug[pivot], aug[col]);

    int inv_pivot = gf_inv(aug[col][col]);
    for (int j = 0; j < 2 * n; ++j)
      aug[col][j] = gf_mul(aug[col][j], inv_pivot);

    for (int r = 0; r < n; ++r) {
      if (r == col)
        continue;
      int factor = aug[r][col];
      if (factor == 0)
        continue;
      for (int j = 0; j < 2 * n; ++j)
        aug[r][j] = gf_sub(aug[r][j], gf_mul(factor, aug[col][j]));
    }
  }

  Matrix inv(n, std::vector<int>(n, 0));
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j)
      inv[i][j] = aug[i][n + j];
  return inv;
}

Matrix build_vandermonde(int rows, int cols)
{
  Matrix V(rows, std::vector<int>(cols, 0));
  for (int r = 0; r < rows; ++r) {
    int a = r + 1;
    V[r][0] = 1;
    for (int p = 1; p < cols; ++p)
      V[r][p] = gf_pow(a, p);
  }
  return V;
}

Matrix build_generator_matrix(int k, int m)
{
  int n = k + m;
  Matrix V = build_vandermonde(n, k);

  Matrix top(k, std::vector<int>(k, 0));
  for (int i = 0; i < k; ++i)
    for (int j = 0; j < k; ++j)
      top[i][j] = V[i][j];

  Matrix top_inv = mat_inv(top);
  return mat_mul(V, top_inv);
}

} // namespace

void init_tables()
{
  if (TABLE_READY)
    return;

  int x = 1;
  for (int i = 0; i < 255; ++i) {
    GF_EXP[i] = x;
    GF_LOG[x] = i;
    x <<= 1;
    if (x & 0x100)
      x ^= PRIM;
  }
  for (int i = 255; i < 512; ++i)
    GF_EXP[i] = GF_EXP[i - 255];

  TABLE_READY = true;
}

std::vector<std::vector<unsigned char>> recover_data_shards(
    const std::vector<int>& available_rows,
    const std::vector<std::vector<unsigned char>>& available_shards,
    int k,
    int m)
{
  if (!TABLE_READY)
    throw std::runtime_error("rs::init_tables() not called");

  if (static_cast<int>(available_rows.size()) < k || static_cast<int>(available_shards.size()) < k)
    throw std::runtime_error("Not enough surviving shards to decode");

  const int shard_len = static_cast<int>(available_shards[0].size());
  for (int i = 1; i < k; ++i) {
    if (static_cast<int>(available_shards[i].size()) != shard_len)
      throw std::runtime_error("Shard size mismatch");
  }

  Matrix G = build_generator_matrix(k, m);

  Matrix A(k, std::vector<int>(k, 0));
  for (int i = 0; i < k; ++i) {
    int row = available_rows[i];
    for (int j = 0; j < k; ++j)
      A[i][j] = G[row][j];
  }

  Matrix A_inv = mat_inv(A);

  std::vector<std::vector<unsigned char>> recovered(k, std::vector<unsigned char>(shard_len, 0));

  for (int out_row = 0; out_row < k; ++out_row) {
    for (int byte_pos = 0; byte_pos < shard_len; ++byte_pos) {
      int s = 0;
      for (int in_row = 0; in_row < k; ++in_row) {
        s = gf_add(s, gf_mul(A_inv[out_row][in_row], available_shards[in_row][byte_pos]));
      }
      recovered[out_row][byte_pos] = static_cast<unsigned char>(s);
    }
  }

  return recovered;
}

} // namespace rs