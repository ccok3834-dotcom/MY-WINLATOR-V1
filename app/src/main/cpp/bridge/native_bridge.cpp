#include <jni.h>
#include <string>
#include <sstream>
#include <vector>
#include <mutex>
#include <cstring>
#include <android/log.h>
#include <android/native_window_jni.h>

#include "mybox64.h"
#include "mywine.h"
#include "graphics.h"

#define LOG_TAG "MYWinlatorNative"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {
    std::mutex g_mutex;
    bool g_initialized = false;
    MyWineProcess g_process;
    mywinlator::WindowManager g_wm;
    mywinlator::SoftwareRenderer g_renderer;
    std::vector<uint32_t> g_rgba_staging;
    std::string g_last_log = "Engine not initialized";
}

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_mywinlator_EmulatorBridge_nativeInit(
    JNIEnv *env, jobject /*thiz*/,
    jstring containerRoot, jlong memoryLimitBytes, jint width, jint height, jboolean preferVulkan
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const char *rootStr = env->GetStringUTFChars(containerRoot, nullptr);
    std::string root = rootStr ? rootStr : ".";
    env->ReleaseStringUTFChars(containerRoot, rootStr);

    if (g_initialized) {
        mywine_process_destroy(&g_process);
        g_initialized = false;
    }

    size_t memLimit = memoryLimitBytes > 0 ? static_cast<size_t>(memoryLimitBytes) : (256ULL * 1024ULL * 1024ULL);
    MyWineStatus st = mywine_process_init(&g_process, root.c_str(), "mywinlator.exe", memLimit);
    if (st != MYWINE_OK) {
        g_last_log = "Failed to initialize MY Wine process runtime (code=" + std::to_string(st) + ")";
        LOGE("%s", g_last_log.c_str());
        return JNI_FALSE;
    }

    int w = width > 0 ? width : 1280;
    int h = height > 0 ? height : 720;
    g_process.desktop_width = w;
    g_process.desktop_height = h;

    auto backend = preferVulkan ? mywinlator::GraphicsBackend::VulkanOptional : mywinlator::GraphicsBackend::Software;
    g_renderer.initialize(w, h, backend);
    g_initialized = true;
    g_last_log = "Initialized MY Box64 + MY Wine + " + g_renderer.backendStatus();
    LOGI("%s", g_last_log.c_str());
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_com_mywinlator_EmulatorBridge_nativeShutdown(JNIEnv * /*env*/, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_initialized) {
        mywine_process_destroy(&g_process);
        g_initialized = false;
        g_last_log = "Engine shut down cleanly";
        LOGI("%s", g_last_log.c_str());
    }
}

JNIEXPORT jstring JNICALL
Java_com_mywinlator_EmulatorBridge_nativeGetStatus(JNIEnv *env, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::ostringstream oss;
    oss << "Initialized: " << (g_initialized ? "YES" : "NO")
        << " | PID: " << (g_initialized ? g_process.pid : 0)
        << " | Steps: " << (g_initialized ? g_process.cpu.instructions_executed : 0)
        << " | APIs: " << (g_initialized ? g_process.api_calls_dispatched : 0)
        << " | Cache(H/M): " << (g_initialized ? g_process.cpu.cache.hits : 0)
        << "/" << (g_initialized ? g_process.cpu.cache.misses : 0)
        << " | Backend: " << g_renderer.backendStatus();
    return env->NewStringUTF(oss.str().c_str());
}

JNIEXPORT jstring JNICALL
Java_com_mywinlator_EmulatorBridge_nativeInspectExe(JNIEnv *env, jobject /*thiz*/, jstring exePath) {
    const char *pathStr = env->GetStringUTFChars(exePath, nullptr);
    std::string path = pathStr ? pathStr : "";
    env->ReleaseStringUTFChars(exePath, pathStr);

    PeImageInfo info;
    MyWineStatus st = mywine_pe_parse_file(path.c_str(), &info);
    std::ostringstream oss;
    if (st != MYWINE_OK || !info.is_valid) {
        oss << "INVALID|" << info.error_msg;
    } else {
        oss << "VALID"
            << "|arch=" << mywine_pe_arch_name(&info)
            << "|sections=" << info.num_sections
            << "|imports=" << info.import_count
            << "|exports=" << info.export_count
            << "|relocs=" << info.reloc_entry_count
            << "|entry=0x" << std::hex << info.entry_point_rva;
    }
    return env->NewStringUTF(oss.str().c_str());
}

JNIEXPORT jstring JNICALL
Java_com_mywinlator_EmulatorBridge_nativeRunExe(JNIEnv *env, jobject /*thiz*/, jstring exePath, jint maxSteps) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) {
        return env->NewStringUTF("ERROR: Native engine not initialized");
    }

    const char *pathStr = env->GetStringUTFChars(exePath, nullptr);
    std::string path = pathStr ? pathStr : "";
    env->ReleaseStringUTFChars(exePath, pathStr);

    MyWineStatus st = mywine_process_load_exe(&g_process, path.c_str());
    if (st != MYWINE_OK) {
        g_last_log = "PE load failed: " + std::string(g_process.main_image.error_msg);
        return env->NewStringUTF(("ERROR: " + g_last_log).c_str());
    }

    uint64_t steps = maxSteps > 0 ? static_cast<uint64_t>(maxSteps) : 1024ULL;
    MyBox64Status runSt = mywine_process_run(&g_process, steps);

    std::ostringstream oss;
    if (runSt == MYBOX64_OK) {
        oss << "OK: Executed " << g_process.cpu.instructions_executed
            << " steps, APIs=" << g_process.api_calls_dispatched
            << " (RAX=0x" << std::hex << g_process.cpu.regs.gpr[REG_RAX]
            << ", RIP=0x" << g_process.cpu.regs.rip << ")";
    } else {
        oss << "STOPPED (code=" << runSt << "): " << g_process.cpu.last_error
            << " | Executed=" << g_process.cpu.instructions_executed;
    }
    g_last_log = oss.str();
    return env->NewStringUTF(g_last_log.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_mywinlator_EmulatorBridge_nativeRunSelfTest(JNIEnv *env, jobject /*thiz*/) {
    MyBox64Cpu cpu;
    if (mybox64_cpu_init(&cpu, 16 * 1024 * 1024, 0x7FF00000ULL, 64 * 1024) != MYBOX64_OK) {
        return env->NewStringUTF("FAIL: CPU init error");
    }
    const uint8_t code[] = {
        0xB8, 0x05, 0x00, 0x00, 0x00,
        0xC1, 0xE0, 0x02,
        0xBB, 0x03, 0x00, 0x00, 0x00,
        0x0F, 0xAF, 0xC3,
        0xFF, 0xC0,
        0xF4
    };
    mybox64_cpu_load_code(&cpu, 0x400000ULL, code, sizeof(code));
    MyBox64Status st = mybox64_cpu_run(&cpu, 32);
    uint64_t rax = cpu.regs.gpr[REG_RAX];
    uint64_t executed = cpu.instructions_executed;
    uint64_t cache_inserts = cpu.cache.inserts;
    mybox64_cpu_destroy(&cpu);

    std::ostringstream oss;
    if (st == MYBOX64_OK && rax == 61) {
        oss << "PASS: MY Box64 Self-Test (((5<<2)*3)+1 = " << rax
            << ", steps=" << executed << ", cached=" << cache_inserts << ")";
    } else {
        oss << "FAIL: status=" << st << ", rax=" << rax;
    }
    return env->NewStringUTF(oss.str().c_str());
}

/* Phase 5: JNI ANativeWindow Surface Blit */
JNIEXPORT jboolean JNICALL
Java_com_mywinlator_EmulatorBridge_nativeBlitToSurface(
    JNIEnv *env, jobject /*thiz*/, jobject surface, jint pointerX, jint pointerY
) {
    if (!surface) return JNI_FALSE;
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    if (!win) return JNI_FALSE;

    std::lock_guard<std::mutex> lock(g_mutex);
    int w = g_renderer.width() > 0 ? g_renderer.width() : 640;
    int h = g_renderer.height() > 0 ? g_renderer.height() : 360;
    if (g_renderer.width() <= 0 || g_renderer.height() <= 0) {
        g_renderer.initialize(w, h, mywinlator::GraphicsBackend::Software);
    }

    ANativeWindow_setBuffersGeometry(win, w, h, WINDOW_FORMAT_RGBA_8888);
    ANativeWindow_Buffer buf;
    if (ANativeWindow_lock(win, &buf, nullptr) != 0) {
        ANativeWindow_release(win);
        return JNI_FALSE;
    }

    g_renderer.drawDesktopFrame(g_wm, pointerX, pointerY);
    g_renderer.convertToRGBA8888(g_rgba_staging);

    auto *dst = static_cast<uint32_t *>(buf.bits);
    int copyW = std::min(w, static_cast<int>(buf.width));
    int copyH = std::min(h, static_cast<int>(buf.height));
    for (int y = 0; y < copyH; ++y) {
        std::memcpy(
            dst + static_cast<size_t>(y) * static_cast<size_t>(buf.stride),
            g_rgba_staging.data() + static_cast<size_t>(y) * static_cast<size_t>(w),
            static_cast<size_t>(copyW) * sizeof(uint32_t)
        );
    }

    ANativeWindow_unlockAndPost(win);
    ANativeWindow_release(win);
    return JNI_TRUE;
}

JNIEXPORT jint JNICALL
Java_com_mywinlator_EmulatorBridge_nativeGraphicsCreateWindow(
    JNIEnv *env, jobject /*thiz*/, jstring title, jint x, jint y, jint width, jint height
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const char *t = env->GetStringUTFChars(title, nullptr);
    std::string str = t ? t : "Window";
    env->ReleaseStringUTFChars(title, t);
    auto *w = g_wm.createWindow(str, x, y, width, height);
    return w ? w->id : -1;
}

JNIEXPORT jboolean JNICALL
Java_com_mywinlator_EmulatorBridge_nativeGraphicsMoveWindow(
    JNIEnv * /*env*/, jobject /*thiz*/, jint id, jint x, jint y
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_wm.moveWindow(id, x, y) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_mywinlator_EmulatorBridge_nativeGraphicsResizeWindow(
    JNIEnv * /*env*/, jobject /*thiz*/, jint id, jint width, jint height
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_wm.resizeWindow(id, width, height) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_mywinlator_EmulatorBridge_nativeGraphicsBringToFront(
    JNIEnv * /*env*/, jobject /*thiz*/, jint id
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_wm.bringToFront(id) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_mywinlator_EmulatorBridge_nativeGraphicsCloseWindow(
    JNIEnv * /*env*/, jobject /*thiz*/, jint id
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_wm.closeWindow(id) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_mywinlator_EmulatorBridge_nativeGraphicsPushInput(
    JNIEnv * /*env*/, jobject /*thiz*/, jint type, jint x, jint y, jint keyCode
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_wm.pushInput({type, x, y, keyCode});
}

} // extern "C"
