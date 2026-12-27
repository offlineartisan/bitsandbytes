#ifndef BITSANDBYTES_RATTLE_H
#define BITSANDBYTES_RATTLE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Safe C ABI slice signatures matching Rattle `#[unsafe(no_mangle)] pub extern "C" fn`:
 * Preconditions: src_ptr != NULL, lut_ptr != NULL, lut_len == 65536,
 *                out_ptr != NULL, out_len == src_len, non-aliasing.
 */
float bnb_quantize_block_base(
    const float* src_ptr, size_t src_len,
    const uint8_t* lut_ptr, size_t lut_len,
    uint8_t* out_ptr, size_t out_len);

float bnb_quantize_block_opt(
    const float* src_ptr, size_t src_len,
    const uint8_t* lut_ptr, size_t lut_len,
    uint8_t* out_ptr, size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* BITSANDBYTES_RATTLE_H */
