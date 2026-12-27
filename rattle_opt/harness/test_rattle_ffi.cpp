// SPDX-License-Identifier: MIT
#include "bitsandbytes_rattle.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <limits>
#include <random>
#include <vector>

using fn_fp32_t = void(*)(float*, float*, float*, unsigned char*, long long, long long);

static constexpr int kLUTSize = 65536;
static constexpr int kCodebookSize = 256;

static std::vector<float> make_codebook() {
    std::vector<float> code(kCodebookSize);
    for (int i = 0; i < kCodebookSize; ++i)
        code[i] = -1.0f + 2.0f * static_cast<float>(i) / 255.0f;
    return code;
}

static std::vector<uint8_t> build_lut(const float* codebook) {
    float midpoints[kCodebookSize - 1];
    for (int i = 0; i < kCodebookSize - 1; ++i)
        midpoints[i] = 0.5f * (codebook[i] + codebook[i + 1]);
    std::vector<uint8_t> lut(kLUTSize);
    int code_idx = 0;
    for (int i = 0; i < kLUTSize; ++i) {
        float val = -1.0f + (2.0f * i) / (kLUTSize - 1);
        while (code_idx < kCodebookSize - 1 && midpoints[code_idx] < val) ++code_idx;
        lut[i] = static_cast<uint8_t>(code_idx);
    }
    return lut;
}

static int check_case(const char* name, fn_fp32_t up_fn, float* code, const uint8_t* lut,
                      std::vector<float> src) {
    size_t n = src.size();
    float amax_up = -1.0f;
    std::vector<uint8_t> out_up(n, 0xAA), out_base(n, 0xAA), out_opt(n, 0xAA);
    up_fn(code, src.data(), &amax_up, out_up.data(), static_cast<long long>(n), static_cast<long long>(n));
    float amax_base = bnb_quantize_block_base(src.data(), n, lut, kLUTSize, out_base.data(), n);
    float amax_opt = bnb_quantize_block_opt(src.data(), n, lut, kLUTSize, out_opt.data(), n);

    uint32_t bu, bb, bo;
    std::memcpy(&bu, &amax_up, 4);
    std::memcpy(&bb, &amax_base, 4);
    std::memcpy(&bo, &amax_opt, 4);
    if (bu != bb || bu != bo) {
        std::fprintf(stderr, "FAIL [%s]: absmax up=0x%08x base=0x%08x opt=0x%08x\n", name, bu, bb, bo);
        return 1;
    }
    for (size_t i = 0; i < n; ++i) {
        if (out_up[i] != out_base[i] || out_up[i] != out_opt[i]) {
            std::fprintf(stderr, "FAIL [%s]: out[%zu] up=%u base=%u opt=%u\n",
                         name, i, out_up[i], out_base[i], out_opt[i]);
            return 1;
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <libbitsandbytes_cpu_baseline.so>\n", argv[0]);
        return 1;
    }
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) { std::fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
    auto up_fn = reinterpret_cast<fn_fp32_t>(dlsym(h, "cquantize_blockwise_cpu_fp32"));
    auto code = make_codebook();
    auto lut = build_lut(code.data());

    std::mt19937 rng(7);
    std::normal_distribution<float> nd(0.0f, 2.5f);
    int errs = 0, cases = 0;
    for (size_t n : {1, 7, 8, 9, 15, 16, 17, 31, 32, 33, 64, 256, 259, 4096}) {
        std::vector<float> src(n);
        for (auto& x : src) x = nd(rng);
        errs += check_case("random", up_fn, code.data(), lut.data(), src);
        ++cases;
    }
    errs += check_case("all_zero", up_fn, code.data(), lut.data(), std::vector<float>(64, 0.0f)); ++cases;
    errs += check_case("neg_zero", up_fn, code.data(), lut.data(), std::vector<float>(64, -0.0f)); ++cases;
    {
        std::vector<float> v(64, 1.5f);
        v[0] = std::numeric_limits<float>::quiet_NaN();
        v[7] = std::numeric_limits<float>::quiet_NaN();
        v[13] = -9.0f;
        errs += check_case("nan_mixed", up_fn, code.data(), lut.data(), v); ++cases;
    }
    {
        std::vector<float> v(64, std::numeric_limits<float>::quiet_NaN());
        errs += check_case("all_nan", up_fn, code.data(), lut.data(), v); ++cases;
    }
    {
        std::vector<float> v(64, 1.0f);
        v[5] = std::numeric_limits<float>::infinity();
        v[12] = -std::numeric_limits<float>::infinity();
        errs += check_case("inf_mixed", up_fn, code.data(), lut.data(), v); ++cases;
    }
    std::printf("RATTLE_FFI_PARITY: %d cases, %d errors\n", cases, errs);
    return errs;
}
