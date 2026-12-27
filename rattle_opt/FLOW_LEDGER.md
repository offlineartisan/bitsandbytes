# FLOW_LEDGER — `bitsandbytes-foundation/bitsandbytes`

## Upstream Snapshot & Baseline
- Base commit: `upstream/main` @ `43bbf8b`
- Compiler: `g++ (GCC) 16.2.1 20260810`, CMake 4.5.1, Ninja 1.13.2, OpenMP 5.2
- CPU: AMD Ryzen 9 7900X3D 12-Core Processor (x86-64 Linux)
- Baseline build: `cmake -S . -B build_cpu -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOMPUTE_BACKEND=cpu && cmake --build build_cpu -j4` (clean, ~1.8s)
- Baseline disassembly inspection: `quantize_cpu_impl<float>._omp_fn.0` emits per-element calls to `std::fabs(float)`, `std::max<float>(const&, const&)`, and `std::clamp<float>(const&, const&, const&)` due to `#pragma GCC target("avx2,fma,no-avx512f")` blocking LTO inlining of globally `-mavx512f`-targeted helpers.
- Baseline exhaustive formula check (`2,130,706,434` binary32 values in `[-1.0f, 1.0f]`):
  - `fmaf((val + 1.0f) * 0.5f, 65535.0f, 0.5f)` vs `(val + 1.0f) * 0.5f * 65535.0f + 0.5f`: `0` diffs
  - `fmaf(val + 1.0f, 32767.5f, 0.5f)` vs FMA & unfused original: `0` diffs
  - `fmaf(val, 32767.5f, 32768.0f)` vs original: `135,104` diffs (discarded!)

### Baseline Shipped Timings (`OMP_NUM_THREADS=1 taskset -c 0`, 25 rounds)
| Case | Median (ns) | Throughput | Digest |
|---|---|---|---|
| `fp32 bs=64 n=64` | 1087.4 | 0.24 GB/s | `90b9db365aa45492` |
| `fp32 bs=64 n=1048576` | 22713984.0 | 0.18 GB/s | `4ccb50118e05dab9` |
| `fp32 bs=256 n=256` | 6783.5 | 0.15 GB/s | `75932bef8fdb453b` |
| `fp32 bs=256 n=1048576` | 18655612.0 | 0.22 GB/s | `c285dc5d7da82c3b` |
| `fp32 bs=4096 n=4096` | 73967.6 | 0.22 GB/s | `370c7d43d6aff18c` |
| `fp32 bs=4096 n=1048576` | 17178327.0 | 0.24 GB/s | `c6a80a293189ea6c` |

## Rattle Proofs (`//base`, `//opt`, `//:libbitsandbytes_rattle.so`)
- Crates: `//base:bitsandbytes_base`, `//opt:bitsandbytes_opt`, `//:bitsandbytes_bridge` (all `#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, **0 axioms**, **0 `unsafe` blocks** — only `#[unsafe(no_mangle)]` on the two C ABI exports).
- Shared reuse: `@rattle_dsp_proofs//dsp_core` (`load_f32x8`, `div32`, `mul32`, `aabb_max_spec`, `robust_min_spec`, `Canon`, `SimdLanes`, `IntSimdLanes`).
- `dup_scan.py --min 2 --extra rattle_opt`: **0 duplicates** of `dsp_core`.
- `bazel test --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=4 --nocache_test_results //base/... //opt/...`: **2/2 PASSED** (`//base:bitsandbytes_base_test`, `//opt:bitsandbytes_opt_test`).
- `bazel build --disk_cache="$RATTLE_BAZEL_DISK_CACHE" --jobs=4 //:bitsandbytes_bridge //:libbitsandbytes_rattle.so`: **PASS**.
- Planted-bug check (Rattle): swapped `a.simd_lt(b).select(b, a)` -> `a.simd_lt(b).select(a, b)` in `vmax_f32x8`; `bazel build //opt:bitsandbytes_opt` FAILED with 1 error (`Target //opt:bitsandbytes_opt failed to build`). Restored clean code -> PASS.
- Codegen audit (`objdump -d bazel-bin/libbitsandbytes_rattle.so`): 256-bit AVX2 `vmovups`/`vandps`/`vmaxps`/`vfmadd231ps` emitted, **0 `ud2` traps** in `bnb_quantize_block_opt`.
- Direct C++ FFI parity (`harness/test_rattle_ffi.cpp` vs unmodified `libbitsandbytes_cpu_baseline.so`): **19 cases, 0 errors** (sizes 1..4096, `all_zero`, `neg_zero`, `nan_mixed`, `all_nan`, `inf_mixed`).
- Cleanroom `dsp_core` candidates: `aabb_max_spec` non-negative monoid (`eq_amax_comm`, `eq_amax_assoc`, `eq_amax_congr`, `hmax8_step_lane` in `opt/proofs/AbsmaxAlgebra.antt`) and `eq_div_one_congr` via `RattleFloats.Proofs.Results.div_rounds`.

## Native C++ Backport & Verification
- Pending...
