# TODOS

## Future: Native .so/FFI KOReader integration

**What:** Rebuild emulator as shared library (.so) callable via LuaJIT FFI. Render to KOReader's blitbuffer instead of /dev/fb0. Enables the "document format" vision where .dsk files are first-class KOReader documents.

**Why:** The subprocess+pipe approach (shipping first) takes over /dev/fb0 directly, so KOReader can't manage the display during gameplay. The .so approach would let the emulator render inside KOReader's UI natively.

**Risks (from eng review outside voice, 2026-04-04):**
- mii_run() has no time-bounded execution (100K instruction batches)
- __attribute__((constructor)) driver registration may break in .so
- GCC vector extensions in mii_video.c may have alignment issues with -fPIC on ARM
- KOReader BlitBuffer is BB4 (4-bit packed), not simple 8-bit grayscale
- Main loop ownership conflict between KOReader and emulator
- 9,800 lines of MII core need to compile as -shared -fPIC

**Depends on:** Subprocess+pipe version shipping and working well. User experience with subprocess approach informs whether native integration is worth the effort.

**Priority:** P3 (nice-to-have, only if subprocess feels limiting)
**Effort:** XL (human: ~3-4 weeks / CC: ~4-5 hours, plus spikes for each risk)
