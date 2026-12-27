# TARGET_SHEET — `bitsandbytes-foundation/bitsandbytes`

- **Repository:** `bitsandbytes-foundation/bitsandbytes` (`upstream/main` @ `43bbf8b`)
- **Local checkout:** `/home/offlineartisan/code/rattle-scratchpad/bitsandbytes`
- **Root license:** MIT (`LICENSE`). `NOTICE.md` notes PyTorch is BSD; `csrc/cpu_ops.cpp` has no separate copyleft header — MIT applies. `rattle-opt` may be published on our fork (`--push-rattle-opt`).
- **CLA/DCO:** None detected in `CONTRIBUTING.md`.
- **AI policy:** No AI ban in `CONTRIBUTING.md`, `CLAUDE.md`, `README.md`, or `CODE_OF_CONDUCT.md`. Repo ships `CLAUDE.md` and `agents/` contributor guides.
- **PR base branch:** `main`
- **PR template:** None present in `.github/`.
- **Formatters / lint hooks (`.pre-commit-config.yaml`):** `clang-format` (`.clang-format`, LLVM-based, 4-space indent, col limit 120, `PointerAlignment: Left`, `Standard: c++17`) on `csrc/`, `ruff`, `ruff-format`, `typos`, trailing whitespace / EOF / LF.
- **Open overlapping PRs:** None touching `csrc/cpu_ops.cpp` or `quantize_cpu_impl` (checked via `gh pr list --repo bitsandbytes-foundation/bitsandbytes --state open`).

## Target Function & Callers

- **File:** `csrc/cpu_ops.cpp:574-664` (`quantize_cpu_impl<T>`)
- **Public exported callers:** `cquantize_blockwise_cpu_fp32`, `cquantize_blockwise_cpu_bf16`, `cquantize_blockwise_cpu_fp16` (`csrc/pythonInterface.cpp:779-795`) -> `quantize_cpu`, `quantize_cpu_bf16`, `quantize_cpu_fp16` (`csrc/cpu_ops.cpp:666-676`).
- **Python caller:** `bitsandbytes/backends/cpu/ops.py:33-68` (`bitsandbytes::quantize_blockwise` CPU kernel).
- **Root cause:** `csrc/cpu_ops.cpp:490-493` wraps `quantize_cpu_impl` in `#pragma GCC push_options` / `#pragma GCC target("avx2,fma,no-avx512f")`, while only `#if defined(_M_ARM64) || defined(__aarch64__)` has a SIMD path. On x86-64, GCC 16.2.1 refuses to inline `std::fabs`, `std::max`, and `std::clamp` (compiled with global `-mavx512f` target flags) into the `avx2,fma,no-avx512f` function, producing per-element out-of-line function calls in both the `absmax` reduction and LUT index quantization loops.

## Build Configurations & Targets

- **Default CPU build:** `cmake -S . -B build_cpu -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOMPUTE_BACKEND=cpu && cmake --build build_cpu` -> `bitsandbytes/libbitsandbytes_cpu.so`
  - Compiler observed: `g++ (GCC) 16.2.1 20260810`
  - Flags observed: `-O3 -DNDEBUG -std=c++17 -flto=auto -fno-fat-lto-objects -fPIC -fvisibility-inlines-hidden -fno-semantic-interposition -mavx512f -mavx512bw -mavx512dq -mavx512vl -mavx512bf16 -mprefer-vector-width=256 -mfma -mavx2 -mf16c -mlzcnt -mbmi -mbmi2 -fopenmp`
- **CUDA/HIP/XPU builds:** Also compile `csrc/cpu_ops.cpp` without global `-mavx2`/`-mf16c`; AVX2+FMA fast path must be guarded by `(defined(__x86_64__) || defined(_M_X64)) && defined(__AVX2__) && defined(__FMA__)`, with a runtime CPUID guard (`__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma")`) or F16C check (`defined(__F16C__)`) so non-AVX2 CPUs fall back cleanly to scalar.
- **CPU / OS:** AMD Ryzen 9 7900X3D 12-Core Processor, x86-64 Linux.
- **Verification coverage:** Native x86-64 Linux (`libbitsandbytes_cpu.so`, standalone C++ parity + edge-case + ASan/UBSan + planted-bug + pinned CPU-0 benchmark). ARM64/NEON, Windows MSVC, CUDA/HIP/XPU not tested.

## Numerical Contract

- **Regime B** (exact IEEE-754 binary32 / integer parity):
  - `absmax`: `robust_max_spec acc (abs x)` starting from `+0.0f` (`robust_max_spec a b = cond (lt b a) a b` from `@rattle_dsp_proofs//dsp_core`). Preserves exact parity with `std::max(acc, std::fabs(x))` across finite values, `±0.0f`, `±inf`, and NaNs (since `acc` starts at `+0.0f` and `robust_max_spec acc NaN = acc`).
  - `norm_to_lut_index`: clamp with `robust_min_spec (robust_max_spec (-1.0f) val) 1.0f`, then `fma(val + 1.0f, 32767.5f, 0.5f)` truncated to `u32`/`uint16_t`. Exhaustively verified over all 2,130,706,434 binary32 values in `[-1.0f, 1.0f]` (`0` differences vs both FMA and unfused `(val + 1.0f) * 0.5f * 65535.0f + 0.5f`).
  - Pre-existing note: `norm_to_lut_index` (line 570) executes `static_cast<uint16_t>(NaN)` if `val` is NaN (e.g., `inf / inf`). Kept unchanged in the scalar path so this PR remains strictly an optimization; the AVX2 clamp `min(max(v, -1), 1)` avoids NaN entering the cast and returns `0` (matching ARM NEON lines 222-223).
