# Mali f16 GEMM fast path for ggml-vulkan (image engine copy: stable-diffusion.cpp's ggml).
# Included by ggml_vk11_patch.cmake through VK11_EXTRA_PATCHES, so it patches the same copy.
#
# Why: ggml's mul_mm reaches ~106 GFLOPS on a Mali-G77 (best tiles); a Mali-style kernel (outer
# product, 8 halfs per 128-bit load, packed f16 multiply-add, no shared memory) reaches ~390 with
# f32 folding and ~550 with pure f16 sums. See mali/gemm.comp.
#
# How: for MUL_MAT with f32 activations and many columns (images, prompts) whose sizes fit the
# kernel (M multiple of 32/64, N and K multiples of 64), ggml_vk_mul_mat_q_f16 first tries this path:
#   1. weights -> f16 (ggml's own to_fp16 dequant for quantized types) -> transposed to K-major,
#   2. activations f32 -> f16, transposed to K-major (reused when the next matmul has the same input),
#   3. the GEMM, split into dispatches of ~6 GFLOP (~10-15 ms) so the GPU (which also draws the screen) is never
#      held for long.
# Unpacking the weights per multiply costs < 0.1 % of the multiply itself for thousands of columns.
#
# On by default on ARM GPUs with fp16: 8x8 tiles, f16 sums folded into f32 every 256 steps of K
# (measured on a Mali-G77 / Arm r32p1, M=4096 N=512: 500-536 GFLOPS, rms error 2.2-2.4e-3 at K=1024
# and 4096; the earlier 4x8 fold-every-64: 388-406 GFLOPS, 1.2e-3; pure f16 8x8: 552-580 but the
# error doubles with K). LLAMACHAT_MALI_GEMM: 0 = off, f16 = pure f16 sums, mix4 = the old 4x8
# fold-every-64 kernel, any other value = on for any GPU (for testing).
#
# Weight cache (image engine copy only by default): step 1 above, for a weight, gives the same f16
# K-major matrix on every diffusion step. It's kept in its own GPU buffer the first time, so later
# steps skip the dequant + transpose entirely (measured ~20% of the fast path's time end to end).
# Budget: LLAMACHAT_MALI_WCACHE_MB (0 = off); default 40% of the GPU heap, at most 6 GB, for the
# stable-diffusion.cpp copy and off for llama.cpp's (chat weights are too big to double).
# A cached copy is dropped whenever its buffer is written or freed (ggml's buffer write paths are
# hooked), and a buffer that keeps being rewritten (weight streaming) is not cached again.

set(_mg_dir ${CMAKE_CURRENT_LIST_DIR}/mali)
set(_mg_gen ${CMAKE_CURRENT_BINARY_DIR}/lc_mali_gen)
set(_mg_headers "")
# name | source | defines
set(_mg_shaders
    "lc_mali_gemm_mix|gemm.comp|-DTM=4 -DTN=8 -DACC=2 -DWGX=8 -DWGY=8 -DUNROLL=8 -DKC=64"
    "lc_mali_gemm_mix8|gemm.comp|-DTM=8 -DTN=8 -DACC=2 -DWGX=8 -DWGY=8 -DUNROLL=8 -DKC=256"
    "lc_mali_gemm_f16|gemm.comp|-DTM=8 -DTN=8 -DACC=0 -DWGX=8 -DWGY=8 -DUNROLL=8 -DKC=64"
    "lc_mali_transpose_f16|transpose.comp|-DSRC_F32=0"
    "lc_mali_transpose_f32|transpose.comp|-DSRC_F32=1")
foreach(_s ${_mg_shaders})
    string(REPLACE "|" ";" _p "${_s}")
    list(GET _p 0 _name)
    list(GET _p 1 _src)
    list(GET _p 2 _defs)
    separate_arguments(_defs)
    add_custom_command(
        OUTPUT ${_mg_gen}/${_name}.h
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_mg_gen}
        # the glslc wrapper: -O without fusing a*b+c into Fma (see glslc_vk11.sh.in)
        COMMAND ${Vulkan_GLSLC_EXECUTABLE} -fshader-stage=compute --target-env=vulkan1.1 -O ${_defs} ${_mg_dir}/${_src} -o ${_mg_gen}/${_name}.spv
        COMMAND ${CMAKE_COMMAND} -DIN=${_mg_gen}/${_name}.spv -DOUT=${_mg_gen}/${_name}.h -DNAME=${_name} -P ${CMAKE_CURRENT_LIST_DIR}/bin2h.cmake
        DEPENDS ${_mg_dir}/${_src} ${CMAKE_CURRENT_LIST_DIR}/bin2h.cmake ${CMAKE_CURRENT_LIST_DIR}/glslc_vk11.sh.in
        COMMENT "Mali GEMM shader ${_name}")
    list(APPEND _mg_headers ${_mg_gen}/${_name}.h)
endforeach()
set(_mg_includes "#pragma once\n#include <cstddef>\n#include <cstdint>\n")
foreach(_h ${_mg_headers})
    get_filename_component(_hn ${_h} NAME)
    string(APPEND _mg_includes "#include \"${_hn}\"\n")
endforeach()
file(MAKE_DIRECTORY ${_mg_gen})
file(WRITE ${_mg_gen}/lc_mali_shaders.h.tmp "${_mg_includes}")
file(COPY_FILE ${_mg_gen}/lc_mali_shaders.h.tmp ${_mg_gen}/lc_mali_shaders.h ONLY_IF_DIFFERENT)
add_custom_target(lc_mali_shaders DEPENDS ${_mg_headers})
add_dependencies(ggml-vulkan lc_mali_shaders)
target_include_directories(ggml-vulkan PRIVATE ${_mg_gen})

# 1. pipelines + mode, before ggml_vk_load_shaders
_vk_patch([[
void ggml_vk_load_shaders(vk_device& device, vk_pipeline requested) {
]] [[
// ---- LlamaChat: Mali f16 GEMM fast path (app/src/main/cpp/vulkan/ggml_vk_mali_gemm.cmake) ----
#include "lc_mali_shaders.h"
#include <map>
#include <mutex>
struct lc_mali_pipes { vk_pipeline gemm_mix, gemm_mix8, gemm_f16, tr_a, tr_b; };
static std::mutex lc_mali_mutex;
static std::map<const vk_device_struct *, lc_mali_pipes> lc_mali_map;
static lc_mali_pipes & lc_mali(const vk_device & device) {
    std::lock_guard<std::mutex> lock(lc_mali_mutex);
    return lc_mali_map[device.get()];
}
// 0: off, 1: 8x8 tiles, f16 sums folded into f32 every 256 steps (4x8 fold/64 where M isn't a
// multiple of 64), 2: 8x8 pure f16 sums, 3: 4x8 folded every 64 (the earlier default)
static int lc_mali_mode(const vk_device & device) {
    const char * e = getenv("LLAMACHAT_MALI_GEMM");
    if (e && strcmp(e, "0") == 0) return 0;
    if (!device->fp16) return 0;
    if (!(e && *e) && device->vendor_id != 0x13B5) return 0;
    if (e && strcmp(e, "f16") == 0) return 2;
    if (e && strcmp(e, "mix4") == 0) return 3;
    return 1;
}
struct lc_mali_gemm_pc { uint32_t M, N, K, nbase, nvalid; };
struct lc_mali_tr_pc { uint32_t rows, cols, rows_valid, cols_valid; };

// ---- weight cache: f16 K-major copies of weights, made once, reused by every step ----
#include <tuple>
#include <climits>
#ifndef LC_MALI_WCACHE_AUTO
#define LC_MALI_WCACHE_AUTO 0
#endif
struct lc_wc_entry { vk_buffer buf; uint64_t size; };
// (buffer, device, offset in buffer, ne0, ne1, type): buffer first, so one buffer's entries are adjacent
using lc_wc_key = std::tuple<const void *, const void *, size_t, int64_t, int64_t, int>;
static std::map<lc_wc_key, lc_wc_entry> lc_wc;
static std::map<const void *, int> lc_wc_rewrites; // buffers whose cached copies were dropped by a write
static uint64_t lc_wc_used = 0;
static bool lc_wc_full_logged = false;
static bool lc_wc_failed = false; // a cache buffer couldn't be allocated: stop caching

// A buffer was written (freed = false) or freed: its cached copies are stale.
static void lc_wc_drop(const void * buffer, bool freed) {
    if (!buffer) return;
    std::lock_guard<std::mutex> lock(lc_mali_mutex);
    auto it = lc_wc.lower_bound(lc_wc_key{ buffer, nullptr, 0, INT64_MIN, INT64_MIN, INT_MIN });
    bool any = false;
    while (it != lc_wc.end() && std::get<0>(it->first) == buffer) {
        lc_wc_used -= it->second.size;
        it = lc_wc.erase(it);
        any = true;
    }
    if (freed) lc_wc_rewrites.erase(buffer); // the address may be reused by an unrelated buffer
    else if (any) lc_wc_rewrites[buffer]++;
}

static uint64_t lc_wc_budget(const vk_device & device) {
    static uint64_t budget = UINT64_MAX;
    if (budget != UINT64_MAX) return budget;
    const char * e = getenv("LLAMACHAT_MALI_WCACHE_MB");
    if (e && *e) {
        budget = (uint64_t) atoll(e) << 20;
    } else if (!LC_MALI_WCACHE_AUTO) {
        budget = 0;
    } else {
        // 40% of the largest device-local heap (on phones it's shared with the system), at most 6 GB
        const vk::PhysicalDeviceMemoryProperties mp = device->physical_device.getMemoryProperties();
        uint64_t heap = 0;
        for (uint32_t i = 0; i < mp.memoryHeapCount; i++) {
            if (mp.memoryHeaps[i].flags & vk::MemoryHeapFlagBits::eDeviceLocal) heap = std::max<uint64_t>(heap, mp.memoryHeaps[i].size);
        }
        budget = std::min<uint64_t>(heap / 10 * 4, 6ull << 30);
    }
    if (budget) GGML_LOG_INFO("ggml_vulkan: Mali GEMM weight cache: up to %llu MB\n", (unsigned long long) (budget >> 20));
    return budget;
}

// The cache buffer for weight [src0] (K-major f16, a_sz bytes): found (fill = false), newly made
// (fill = true: the caller writes it), or null (not cacheable / over budget).
static vk_buffer lc_wc_get(ggml_backend_vk_context * ctx, const ggml_tensor * src0, uint64_t a_sz, bool & fill) {
    fill = false;
    if (!src0->buffer || ggml_backend_buffer_get_usage(src0->buffer) != GGML_BACKEND_BUFFER_USAGE_WEIGHTS) return nullptr;
    const uint64_t budget = lc_wc_budget(ctx->device);
    if (budget == 0) return nullptr;
    const size_t off = (size_t) ((const char *) src0->data - (const char *) ggml_backend_buffer_get_base(src0->buffer));
    const lc_wc_key key{ src0->buffer, ctx->device.get(), off, src0->ne[0], src0->ne[1], (int) src0->type };
    std::lock_guard<std::mutex> lock(lc_mali_mutex);
    auto it = lc_wc.find(key);
    if (it != lc_wc.end()) return it->second.buf;
    auto rw = lc_wc_rewrites.find(src0->buffer);
    if (rw != lc_wc_rewrites.end() && rw->second >= 2) return nullptr; // streamed weights: don't churn
    if (lc_wc_failed || lc_wc_used + a_sz > budget) {
        if (!lc_wc_full_logged) {
            lc_wc_full_logged = true;
            GGML_LOG_INFO("ggml_vulkan: Mali GEMM weight cache full (%llu MB, %zu weights); the rest are prepared per step\n",
                          (unsigned long long) (lc_wc_used >> 20), lc_wc.size());
        }
        return nullptr;
    }
    vk_buffer buf;
    try {
        buf = ggml_vk_create_buffer_device(ctx->device, a_sz);
    } catch (const std::exception & e) {
        lc_wc_failed = true;
        GGML_LOG_WARN("ggml_vulkan: Mali GEMM weight cache stopped at %llu MB: %s\n", (unsigned long long) (lc_wc_used >> 20), e.what());
        return nullptr;
    }
    lc_wc[key] = lc_wc_entry{ buf, a_sz };
    lc_wc_used += a_sz;
    fill = true;
    return buf;
}

void ggml_vk_load_shaders(vk_device& device, vk_pipeline requested) {
]])

# 2. create the pipelines with the others (compiled lazily, like ggml's)
_vk_patch([[
    ggml_vk_create_pipeline(device, device->pipeline_matmul_split_k_reduce, "split_k_reduce", split_k_reduce_len, split_k_reduce_data, "main", 2, 2 * sizeof(uint32_t), {256 * 4, 1, 1}, {}, 1);
]] [[
    ggml_vk_create_pipeline(device, device->pipeline_matmul_split_k_reduce, "split_k_reduce", split_k_reduce_len, split_k_reduce_data, "main", 2, 2 * sizeof(uint32_t), {256 * 4, 1, 1}, {}, 1);
    {
        lc_mali_pipes & lp = lc_mali(device);
        ggml_vk_create_pipeline(device, lp.gemm_mix, "lc_mali_gemm_mix", lc_mali_gemm_mix_size, lc_mali_gemm_mix, "main", 3, sizeof(lc_mali_gemm_pc), {32, 64, 1}, {}, 1);
        ggml_vk_create_pipeline(device, lp.gemm_mix8, "lc_mali_gemm_mix8", lc_mali_gemm_mix8_size, lc_mali_gemm_mix8, "main", 3, sizeof(lc_mali_gemm_pc), {64, 64, 1}, {}, 1);
        ggml_vk_create_pipeline(device, lp.gemm_f16, "lc_mali_gemm_f16", lc_mali_gemm_f16_size, lc_mali_gemm_f16, "main", 3, sizeof(lc_mali_gemm_pc), {64, 64, 1}, {}, 1);
        ggml_vk_create_pipeline(device, lp.tr_a, "lc_mali_transpose_f16", lc_mali_transpose_f16_size, lc_mali_transpose_f16, "main", 2, sizeof(lc_mali_tr_pc), {8, 8, 1}, {}, 1);
        ggml_vk_create_pipeline(device, lp.tr_b, "lc_mali_transpose_f32", lc_mali_transpose_f32_size, lc_mali_transpose_f32, "main", 2, sizeof(lc_mali_tr_pc), {8, 8, 1}, {}, 1);
    }
]])

# 3. the fast path, tried first by ggml_vk_mul_mat_q_f16 (signature differs between the
#    stable-diffusion.cpp and llama.cpp copies of ggml)
set(_mg_fn [[
static bool lc_mali_gemm_try(ggml_backend_vk_context * ctx, vk_context & subctx, const ggml_tensor * src0, const ggml_tensor * src1, ggml_tensor * dst) {
    const int mode = lc_mali_mode(ctx->device);
    if (mode == 0) return false;
    if (src1->type != GGML_TYPE_F32 || dst->type != GGML_TYPE_F32) return false;
    // 2D, or a batch of independent 2D multiplies with the same batch shape (e.g. attention heads)
    if (src0->ne[2] != src1->ne[2] || src0->ne[3] != src1->ne[3]) return false;
    if (!ggml_is_contiguous(src0) || !ggml_is_contiguous(src1) || !ggml_is_contiguous(dst)) return false;
    if (get_misalign_bytes(ctx, src0) || get_misalign_bytes(ctx, src1) || get_misalign_bytes(ctx, dst)) return false;
    const uint32_t M = (uint32_t) src0->ne[1], K = (uint32_t) src0->ne[0], N = (uint32_t) src1->ne[1];
    const uint32_t batches = (uint32_t) (src0->ne[2] * src0->ne[3]);
    // kernel: 8x8 tiles need M % 64 == 0; the folded default falls back to 4x8 tiles (M % 32 == 0)
    const int kern = (mode == 1 && M % 64) ? 3 : mode;
    const uint32_t tile_m = kern == 3 ? 32 : 64;
    // N (columns: tokens / image patches) and K are padded up to multiples of 64 with zeros; M is not
    if (M % tile_m || K % 8 || N < 64) return false;
    const uint32_t Np = (N + 63) / 64 * 64, Kp = (K + 63) / 64 * 64;
    // K-quants go through ggml's dequant shaders, which are correct on Mali (checked on a Mali-G77:
    // q4_K / q5_K / q6_K match the CPU) but came out wrong on lavapipe; so they are on for ARM GPUs
    // and opt-in elsewhere. LLAMACHAT_MALI_GEMM_KQUANTS=1 / 0 forces them on / off.
    switch (src0->type) {
        case GGML_TYPE_Q2_K: case GGML_TYPE_Q3_K: case GGML_TYPE_Q4_K: case GGML_TYPE_Q5_K: case GGML_TYPE_Q6_K: {
            const char * kq = getenv("LLAMACHAT_MALI_GEMM_KQUANTS");
            const bool on = kq ? strcmp(kq, "1") == 0 : ctx->device->vendor_id == 0x13B5;
            if (!on) return false;
            break;
        }
        default: break;
    }
    // f16 and f32 go straight into the transpose; other types are dequantized by ggml's to_fp16 first
    vk_pipeline to_fp16 = nullptr;
    if (src0->type != GGML_TYPE_F16 && src0->type != GGML_TYPE_F32) {
        to_fp16 = ggml_vk_get_to_fp16(ctx, src0->type);
        if (!to_fp16) return false;
    }
    // per-batch slices (bytes) and the alignment descriptor offsets need
    const uint64_t a_slice = src0->nb[2], b_slice = src1->nb[2], d_slice = dst->nb[2];
    const uint64_t align = ctx->device->properties.limits.minStorageBufferOffsetAlignment;
    if (batches > 1 && (a_slice % align || b_slice % align || d_slice % align)) return false;
    const uint64_t a_sz = (uint64_t) M * Kp * 2, b_sz = (uint64_t) Np * Kp * 2, d_sz = (uint64_t) M * N * 4;
    const uint64_t a16_sz = (uint64_t) M * K * 2; // dequantized weights, unpadded
    const uint64_t maxr = ctx->device->properties.limits.maxStorageBufferRange;
    if (a_sz > maxr || b_sz > maxr || d_sz > maxr || a_slice > maxr || b_slice > maxr) return false;

    static bool logged = false;
    if (!logged) {
        logged = true;
        GGML_LOG_INFO("ggml_vulkan: Mali GEMM fast path on (%s)\n",
                      mode == 2 ? "8x8, f16 sums" : mode == 3 ? "4x8, f32 folding every 64" : "8x8, f32 folding every 256");
    }

    lc_mali_pipes & lp = lc_mali(ctx->device);
    vk_pipeline & gemm = kern == 2 ? lp.gemm_f16 : kern == 3 ? lp.gemm_mix : lp.gemm_mix8;
    // profiling only (results become wrong): LLAMACHAT_MALI_GEMM_SKIP with 'a' (weight prep), 'b' (input prep)
    const char * skip = getenv("LLAMACHAT_MALI_GEMM_SKIP");
    const bool skip_a = skip && strchr(skip, 'a'), skip_b = skip && strchr(skip, 'b');
    // a weight prepared on an earlier step (or prepared now, into its cache buffer)
    bool wc_fill = false;
    vk_buffer wc_buf = (batches == 1 && !skip_a) ? lc_wc_get(ctx, src0, a_sz, wc_fill) : nullptr;
    const bool prep_a = !skip_a && (!wc_buf || wc_fill);
    vk_buffer d_A = wc_buf ? wc_buf : ctx->prealloc_x; // re-read below if prealloc_x is reallocated

    // ~6 GFLOP per dispatch: ~10-15 ms on a Mali-G77, so the GPU (which also draws the screen) is
    // never held long enough to stutter the UI (compute jobs can't be preempted)
    const uint64_t flops_per_col = 2ull * M * Kp;
    uint32_t chunk = (uint32_t) std::max<uint64_t>(64, (6000000000ull / flops_per_col) / 64 * 64);
    chunk = std::min(chunk, Np);
    const uint32_t nchunks = (Np + chunk - 1) / chunk;

    if (!wc_buf && ctx->prealloc_size_x < a_sz) { ctx->prealloc_size_x = a_sz; ggml_vk_preallocate_buffers(ctx, subctx); }
    if (ctx->prealloc_size_y < b_sz) { ctx->prealloc_size_y = b_sz; ggml_vk_preallocate_buffers(ctx, subctx); }
    if (prep_a && to_fp16 && ctx->prealloc_size_split_k < a16_sz) { ctx->prealloc_size_split_k = a16_sz; ggml_vk_preallocate_buffers(ctx, subctx); }
    if (!wc_buf) d_A = ctx->prealloc_x;
    if (to_fp16) ggml_pipeline_request_descriptor_sets(ctx, to_fp16, batches);
    vk_pipeline & tr_a = src0->type == GGML_TYPE_F32 ? lp.tr_b : lp.tr_a; // f32 -> f16 transpose for f32 weights
    ggml_pipeline_request_descriptor_sets(ctx, tr_a, batches);
    ggml_pipeline_request_descriptor_sets(ctx, lp.tr_b, batches);
    ggml_pipeline_request_descriptor_sets(ctx, gemm, nchunks * batches);

    vk_buffer d_Qx = nullptr, d_Qy = nullptr;
    size_t qx_off = 0, qy_off = 0;
    if (ctx->device->uma) {
        ggml_vk_host_get(ctx->device, src0->data, d_Qx, qx_off);
        ggml_vk_host_get(ctx->device, src1->data, d_Qy, qy_off);
    }
    if (!d_Qx) { d_Qx = ((ggml_backend_vk_buffer_context *) src0->buffer->context)->dev_buffer; qx_off = vk_tensor_offset(src0) + src0->view_offs; }
    if (!d_Qy) { d_Qy = ((ggml_backend_vk_buffer_context *) src1->buffer->context)->dev_buffer; qy_off = vk_tensor_offset(src1) + src1->view_offs; }
    vk_buffer d_D = ((ggml_backend_vk_buffer_context *) dst->buffer->context)->dev_buffer;
    const uint64_t d_off = vk_tensor_offset(dst) + dst->view_offs;
    GGML_ASSERT(d_Qx && d_Qy && d_D);
    const uint64_t a_bytes = batches > 1 ? a_slice : ggml_nbytes(src0);
    const uint64_t b_bytes = batches > 1 ? b_slice : ggml_nbytes(src1);

    for (uint32_t bt = 0; bt < batches; bt++) {
        // 1. weights -> K-major f16 in prealloc_x, or in the weight's cache buffer (first step only)
        if (prep_a && !wc_buf && (ctx->prealloc_x_need_sync || bt > 0)) ggml_vk_sync_buffers(ctx, subctx);
        vk_subbuffer a16 = { d_Qx, qx_off + bt * a_slice, a_bytes };
        if (to_fp16 && prep_a) {
            ggml_vk_sync_buffers(ctx, subctx); // prealloc_split_k may still be in use by an earlier op
            const std::vector<uint32_t> pc = { M, K, K, K, M * K };
            ggml_vk_dispatch_pipeline(ctx, subctx, to_fp16, { vk_subbuffer{ d_Qx, qx_off + bt * a_slice, a_bytes }, vk_subbuffer{ ctx->prealloc_split_k, 0, a16_sz } },
                                      pc, { M * K, 1, 1 });
            ggml_vk_sync_buffers(ctx, subctx);
            a16 = { ctx->prealloc_split_k, 0, a16_sz };
        }
        if (prep_a) ggml_vk_dispatch_pipeline(ctx, subctx, tr_a, { a16, vk_subbuffer{ d_A, 0, a_sz } }, lc_mali_tr_pc{ M, Kp, M, K }, { Kp / 8, M / 8, 1 });

        // 2. activations -> K-major f16 in prealloc_y (kept when the next 2D matmul has the same input)
        if (!skip_b && (batches > 1 || ctx->prealloc_y_last_pipeline_used != lp.tr_b.get() || ctx->prealloc_y_last_tensor_used != src1 || ctx->prealloc_y_last_k_padded)) {
            if (ctx->prealloc_y_need_sync || bt > 0) ggml_vk_sync_buffers(ctx, subctx);
            ggml_vk_dispatch_pipeline(ctx, subctx, lp.tr_b, { vk_subbuffer{ d_Qy, qy_off + bt * b_slice, b_bytes }, vk_subbuffer{ ctx->prealloc_y, 0, b_sz } },
                                      lc_mali_tr_pc{ Np, Kp, N, K }, { Kp / 8, Np / 8, 1 });
            ctx->prealloc_y_last_pipeline_used = batches > 1 ? nullptr : lp.tr_b.get();
            ctx->prealloc_y_last_tensor_used = src1;
            ctx->prealloc_y_last_k_padded = false;
        }
        ggml_vk_sync_buffers(ctx, subctx);

        // 3. the GEMM, in short dispatches
        for (uint32_t n0 = 0; n0 < Np; n0 += chunk) {
            const uint32_t nc = std::min(chunk, Np - n0);
            ggml_vk_dispatch_pipeline(ctx, subctx, gemm,
                                      { vk_subbuffer{ d_A, 0, a_sz }, vk_subbuffer{ ctx->prealloc_y, 0, b_sz }, vk_subbuffer{ d_D, d_off + bt * d_slice, d_sz } },
                                      lc_mali_gemm_pc{ M, Np, Kp, n0, N }, { M, nc, 1 });
        }
    }
    if (!wc_buf) ctx->prealloc_x_need_sync = true;
    ctx->prealloc_y_need_sync = true;
    return true;
}
]])
set(_mg_sig_sd [[
static void ggml_vk_mul_mat_q_f16(ggml_backend_vk_context* ctx, vk_context& subctx, const ggml_tensor* src0, const ggml_tensor* src1, ggml_tensor* dst, bool disable_split_k, const std::function<void(vk_subbuffer)>& prepare_y = {}) {
]])
set(_mg_sig_llama [[
static void ggml_vk_mul_mat_q_f16(ggml_backend_vk_context * ctx, vk_context& subctx, const ggml_tensor * src0, const ggml_tensor * src1, ggml_tensor * dst, bool disable_split_k) {
]])
string(FIND "${_vk}" "${_mg_sig_sd}" _mg_pos)
if(NOT _mg_pos EQUAL -1)
    # image engine: weight cache on by default
    _vk_patch("// ---- weight cache: f16 K-major copies" "#define LC_MALI_WCACHE_AUTO 1\n// ---- weight cache: f16 K-major copies")
    _vk_patch("${_mg_sig_sd}" "${_mg_fn}\n${_mg_sig_sd}    if (!prepare_y && lc_mali_gemm_try(ctx, subctx, src0, src1, dst)) return;\n")
else()
    _vk_patch("${_mg_sig_llama}" "${_mg_fn}\n${_mg_sig_llama}    if (lc_mali_gemm_try(ctx, subctx, src0, src1, dst)) return;\n")
endif()

# 4. weight cache invalidation: every way ggml writes to (or frees) a Vulkan buffer
_vk_patch([[    VK_LOG_MEMORY("ggml_backend_vk_buffer_free_buffer()");
]] [[    VK_LOG_MEMORY("ggml_backend_vk_buffer_free_buffer()");
    lc_wc_drop(buffer, true);
]])
_vk_patch([[    VK_LOG_DEBUG("ggml_backend_vk_buffer_memset_tensor(]] [[    lc_wc_drop(buffer, false);
    VK_LOG_DEBUG("ggml_backend_vk_buffer_memset_tensor(]])
_vk_patch([[    VK_LOG_DEBUG("ggml_backend_vk_buffer_set_tensor(]] [[    lc_wc_drop(buffer, false);
    VK_LOG_DEBUG("ggml_backend_vk_buffer_set_tensor(]])
_vk_patch([[    VK_LOG_DEBUG("ggml_backend_vk_buffer_set_tensor_2d(]] [[    lc_wc_drop(buffer, false);
    VK_LOG_DEBUG("ggml_backend_vk_buffer_set_tensor_2d(]])
_vk_patch([[bool ggml_backend_vk_buffer_cpy_tensor(ggml_backend_buffer_t buffer, const ggml_tensor * src, ggml_tensor * dst) {
]] [[bool ggml_backend_vk_buffer_cpy_tensor(ggml_backend_buffer_t buffer, const ggml_tensor * src, ggml_tensor * dst) {
    lc_wc_drop(dst->buffer, false);
]])
_vk_patch([[void ggml_backend_vk_buffer_clear(ggml_backend_buffer_t buffer, uint8_t value) {
]] [[void ggml_backend_vk_buffer_clear(ggml_backend_buffer_t buffer, uint8_t value) {
    lc_wc_drop(buffer, false);
]])
_vk_patch([[    VK_LOG_DEBUG("ggml_backend_vk_set_tensor_2d_async(" << size << ", " << n_copies << ")");
]] [[    VK_LOG_DEBUG("ggml_backend_vk_set_tensor_2d_async(" << size << ", " << n_copies << ")");
    lc_wc_drop(tensor->buffer, false);
]])
_vk_patch([[    VK_LOG_DEBUG("ggml_backend_vk_cpy_tensor_async(]] [[    lc_wc_drop(dst->buffer, false);
    VK_LOG_DEBUG("ggml_backend_vk_cpy_tensor_async(]])
