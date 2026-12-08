// Dunia uses exact physical ranges for its small-block allocator.
#include "generated/default/FarCry3_funcs.h"
#include <dlfcn.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

// ReXGlue 0.13.1 rounds the inclusive upper limit up to the next page.
// Top-down allocation can consequently return a block one page outside a
// fixed physical range. Dunia derives slab indices from the physical address.
extern "C" void __imp__MmAllocatePhysicalMemoryEx(PPCContext& ctx, u8* base) {
  using Entry = void (*)(PPCContext&, u8*);
  static const auto original = reinterpret_cast<Entry>(
      dlsym(RTLD_NEXT, "__imp__MmAllocatePhysicalMemoryEx"));
  if (!original) std::abort();
  const u32 max_address = ctx.r7.u32;
  if (ctx.r6.u32 != 0 && max_address != UINT32_MAX &&
      (max_address & 4095u) == 4095u && !(ctx.r5.u32 & 0xA0000000u)) {
    ctx.r7.u64 = max_address & ~4095u;
  }
  original(ctx, base);
}

#ifdef FC3_AUDIO_DIAGNOSTICS
namespace {
FILE* DiagLog() {
  static std::mutex m;
  static FILE* f = []() {
    const char* path = std::getenv("FC3_AUDIO_DIAGNOSTICS_LOG");
    FILE* fp = path && *path ? std::fopen(path, "w") : nullptr;
    return fp ? fp : stderr;
  }();
  return f;
}
std::mutex& DiagMutex() {
  static std::mutex m;
  return m;
}
inline const u8* GuestToHostSafe(u8* base, u32 addr) {
  if (!addr) return nullptr;
  const std::size_t off = addr >= 0xE0000000u ? 0x1000u : 0u;
  return base + addr + off;
}
inline u32 ReadBE32(u8* base, u32 addr) {
  const auto* p = reinterpret_cast<const u32*>(GuestToHostSafe(base, addr));
  return p ? __builtin_bswap32(*p) : 0;
}
}  // namespace

extern "C" void __imp__XAudioGetSpeakerConfig(PPCContext& ctx, u8* base) {
  using Entry = void (*)(PPCContext&, u8*);
  static const auto original =
      reinterpret_cast<Entry>(dlsym(RTLD_NEXT, "__imp__XAudioGetSpeakerConfig"));
  const u32 out_ptr = ctx.r3.u32;
  original(ctx, base);
  std::lock_guard<std::mutex> lk(DiagMutex());
  std::fprintf(DiagLog(), "XAudioGetSpeakerConfig(r3=%08X) -> ret=%08X val=%08X lr=%llX\n",
               out_ptr, ctx.r3.u32, ReadBE32(base, out_ptr), (unsigned long long)ctx.lr);
  std::fflush(DiagLog());
}

extern "C" void __imp__XAudioRegisterRenderDriverClient(PPCContext& ctx, u8* base) {
  using Entry = void (*)(PPCContext&, u8*);
  static const auto original = reinterpret_cast<Entry>(
      dlsym(RTLD_NEXT, "__imp__XAudioRegisterRenderDriverClient"));
  const u32 param_ptr = ctx.r3.u32;
  const u32 drv_ptr = ctx.r4.u32;
  const u32 cb = ReadBE32(base, param_ptr);
  const u32 cb_arg = ReadBE32(base, param_ptr + 4);
  original(ctx, base);
  const u32 drv_id = ReadBE32(base, drv_ptr);
  std::lock_guard<std::mutex> lk(DiagMutex());
  std::fprintf(DiagLog(),
               "XAudioRegister(cb=%08X arg=%08X drv_ptr=%08X) -> ret=%08X drv_id=%08X lr=%llX\n",
               cb, cb_arg, drv_ptr, ctx.r3.u32, drv_id, (unsigned long long)ctx.lr);
  std::fflush(DiagLog());
}

extern "C" void __imp__XAudioUnregisterRenderDriverClient(PPCContext& ctx, u8* base) {
  using Entry = void (*)(PPCContext&, u8*);
  static const auto original = reinterpret_cast<Entry>(
      dlsym(RTLD_NEXT, "__imp__XAudioUnregisterRenderDriverClient"));
  const u32 drv_id = ctx.r3.u32;
  original(ctx, base);
  std::lock_guard<std::mutex> lk(DiagMutex());
  std::fprintf(DiagLog(), "XAudioUnregister(drv=%08X) -> ret=%08X lr=%llX\n",
               drv_id, ctx.r3.u32, (unsigned long long)ctx.lr);
  std::fflush(DiagLog());
}

extern "C" void __imp__XAudioSubmitRenderDriverFrame(PPCContext& ctx, u8* base) {
  using Entry = void (*)(PPCContext&, u8*);
  static const auto original = reinterpret_cast<Entry>(
      dlsym(RTLD_NEXT, "__imp__XAudioSubmitRenderDriverFrame"));
  const u32 drv_id = ctx.r3.u32;
  const u32 samples_addr = ctx.r4.u32;
  static std::atomic<uint64_t> counts[8]{};
  const uint32_t slot = (drv_id & 7u);
  const uint64_t c = counts[slot].fetch_add(1, std::memory_order_relaxed);
  if (c < 5 || (c % 200 == 0)) {
    float ch_peak[6]{};
    int nz = 0;
    const auto* raw = reinterpret_cast<const u32*>(GuestToHostSafe(base, samples_addr));
    if (raw) {
      for (int i = 0; i < 1536; ++i) {
        u32 bits = __builtin_bswap32(raw[i]);
        float v;
        std::memcpy(&v, &bits, 4);
        if (v != 0.0f) ++nz;
        float av = std::fabs(v);
        int ch = i / 256;
        if (av > ch_peak[ch]) ch_peak[ch] = av;
      }
    }
    std::lock_guard<std::mutex> lk(DiagMutex());
    std::fprintf(DiagLog(),
                 "XAudioSubmit(drv=%08X #%llu buf=%08X nz=%d peaks=[%.4f,%.4f,%.4f,%.4f,%.4f,%.4f] lr=%llX)\n",
                 drv_id, (unsigned long long)c, samples_addr, nz,
                 ch_peak[0], ch_peak[1], ch_peak[2], ch_peak[3], ch_peak[4], ch_peak[5],
                 (unsigned long long)ctx.lr);
    std::fflush(DiagLog());
  }
  original(ctx, base);
}

extern "C" void __imp__VdSwap(PPCContext& ctx, u8* base) {
  using Entry = void (*)(PPCContext&, u8*);
  static const auto original = reinterpret_cast<Entry>(dlsym(RTLD_NEXT, "__imp__VdSwap"));
  static std::atomic<uint64_t> swaps{0};
  const uint64_t s = swaps.fetch_add(1, std::memory_order_relaxed);
  if (s % 100 == 0) {
    std::lock_guard<std::mutex> lk(DiagMutex());
    std::fprintf(DiagLog(), "VdSwap #%llu front=%08X\n", (unsigned long long)s, ctx.r3.u32);
    std::fflush(DiagLog());
  }
  original(ctx, base);
}
#endif
