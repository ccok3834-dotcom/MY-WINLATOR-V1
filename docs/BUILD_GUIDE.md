# Build Guide (GitHub Actions & Termux)

## Method 1: Build APK Using Only an Android Phone (GitHub Actions)

1. Create a free GitHub account and a new repository named `MY-WINLATOR-V1`.
2. Upload the contents of this project folder (including `.github/workflows/build-apk.yml`).
3. Open the **Actions** tab on GitHub.
4. The workflow `Build MY Winlator V1 APK` runs automatically:
   - First, it compiles and runs `tests/test_runner.c` (50 unit checks).
   - Then, it installs JDK 17, Android SDK 34, CMake 3.22.1, and NDK 26.1.
   - Finally, it runs `gradle assembleDebug` and uploads `MY-Winlator-V1-debug-apk`.
5. Download the ZIP artifact from the workflow summary, extract `app-debug.apk`, and install it on Android 11+ (ARM64).

## Method 2: Build & Run Native Tests in Termux

```bash
pkg update && pkg install -y clang make
clang -std=c11 -Wall -Wextra -Werror \
  -Iapp/src/main/cpp -Iapp/src/main/cpp/mybox64 -Iapp/src/main/cpp/mywine \
  app/src/main/cpp/mybox64/*.c \
  app/src/main/cpp/mywine/*.c \
  tests/test_runner.c \
  -o test_runner && ./test_runner
```

## Common Build Error Fixes

- **CMake version not found:** In Android Studio SDK Manager (or `sdkmanager`), install `cmake;3.22.1`.
- **NDK missing:** Install `ndk;26.1.10909125` and set `ndk.dir` only if using older tooling; AGP 8.5 handles NDK automatically.
- **UnsatisfiedLinkError on device:** Confirm your phone uses `arm64-v8a` (64-bit ARM). 32-bit `armeabi-v7a` is intentionally excluded in V1.
- **Gradle out of memory:** Lower `org.gradle.jvmargs` in `gradle.properties` to `-Xmx1024m`.
