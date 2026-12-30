# MY Winlator V1 — Original Android PC Emulator Architecture

MY Winlator V1 is an original, from-scratch educational and foundational Android (ARM64) PC emulator project written in **Kotlin, C11, C++17, CMake, and Gradle**. It does **not** copy code from Wine or Box64.

## Project Structure

- `app/src/main/java/com/mywinlator/` — Android UI, Container Isolation, SAF File Import, PE Inspector, JNI Bridge
- `app/src/main/cpp/mybox64/` — Original x86_64 register file, virtual memory manager, instruction decoder, executor, and AArch64 instruction encoder
- `app/src/main/cpp/mywine/` — Original PE32/PE32+ file parser, DLL symbol registry, isolated process manager, and core Win32 `KERNEL32` APIs
- `app/src/main/cpp/graphics/` — C++ Window Manager and Software Rasterizer (`ARGB_8888`) with automatic fallback from optional Vulkan
- `app/src/main/cpp/bridge/` — JNI bridge connecting Kotlin UI to native C/C++ engines
- `tests/test_runner.c` — Automated C unit tests for CPU, ALU, memory, PE32+ parser, DLL imports, and Win32 APIs
- `.github/workflows/build-apk.yml` — Automated Cloud APK build workflow (works directly from an Android phone via GitHub)

## Quick Test (Linux / Termux)

```bash
gcc -std=c11 -Wall -Wextra -Werror \
  -Iapp/src/main/cpp -Iapp/src/main/cpp/mybox64 -Iapp/src/main/cpp/mywine \
  app/src/main/cpp/mybox64/*.c \
  app/src/main/cpp/mywine/*.c \
  tests/test_runner.c \
  -o /tmp/mywinlator_test_runner && /tmp/mywinlator_test_runner
```

## Build APK on Android Phone (GitHub Actions)

See `docs/BUILD_GUIDE.md` for step-by-step instructions.
See `docs/STATUS.md` for an honest breakdown of **implemented** vs **planned** features.
