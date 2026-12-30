package com.mywinlator

import android.view.Surface

/**
 * JNI bridge connecting the Android Kotlin layer to the native C/C++
 * MY Box64 CPU Emulator, MY Wine PE Loader / Win32 API Layer, and Graphics Engine.
 */
object EmulatorBridge {
    private var libraryLoaded = false
    private var loadError: String? = null

    init {
        try {
            System.loadLibrary("mywinlator")
            libraryLoaded = true
        } catch (e: UnsatisfiedLinkError) {
            libraryLoaded = false
            loadError = e.message ?: "Failed to load libmywinlator.so"
        }
    }

    fun isAvailable(): Boolean = libraryLoaded
    fun getLoadError(): String? = loadError

    fun initEngine(
        containerRoot: String,
        memoryLimitBytes: Long,
        width: Int,
        height: Int,
        preferVulkan: Boolean
    ): Boolean {
        if (!libraryLoaded) return false
        return nativeInit(containerRoot, memoryLimitBytes, width, height, preferVulkan)
    }

    fun shutdownEngine() {
        if (libraryLoaded) nativeShutdown()
    }

    fun getStatus(): String {
        return if (libraryLoaded) nativeGetStatus()
        else "Native library unavailable: ${loadError ?: "unknown"}"
    }

    fun inspectExe(exePath: String): String {
        return if (libraryLoaded) nativeInspectExe(exePath)
        else "INVALID|Native library unavailable"
    }

    fun runExe(exePath: String, maxSteps: Int = 1024): String {
        return if (libraryLoaded) nativeRunExe(exePath, maxSteps)
        else "ERROR: Native library unavailable"
    }

    fun runSelfTest(): String {
        return if (libraryLoaded) nativeRunSelfTest()
        else "FAIL: Native library unavailable"
    }

    /* Phase 5 Graphics & Android Surface Blit */
    fun blitToSurface(surface: Surface, pointerX: Int, pointerY: Int): Boolean {
        return libraryLoaded && nativeBlitToSurface(surface, pointerX, pointerY)
    }

    fun createWindow(title: String, x: Int, y: Int, width: Int, height: Int): Int {
        return if (libraryLoaded) nativeGraphicsCreateWindow(title, x, y, width, height) else -1
    }

    fun moveWindow(id: Int, x: Int, y: Int): Boolean =
        libraryLoaded && nativeGraphicsMoveWindow(id, x, y)

    fun resizeWindow(id: Int, width: Int, height: Int): Boolean =
        libraryLoaded && nativeGraphicsResizeWindow(id, width, height)

    fun bringWindowToFront(id: Int): Boolean =
        libraryLoaded && nativeGraphicsBringToFront(id)

    fun closeWindow(id: Int): Boolean =
        libraryLoaded && nativeGraphicsCloseWindow(id)

    fun pushInput(type: Int, x: Int, y: Int, keyCode: Int) {
        if (libraryLoaded) nativeGraphicsPushInput(type, x, y, keyCode)
    }

    private external fun nativeInit(
        containerRoot: String,
        memoryLimitBytes: Long,
        width: Int,
        height: Int,
        preferVulkan: Boolean
    ): Boolean

    private external fun nativeShutdown()
    private external fun nativeGetStatus(): String
    private external fun nativeInspectExe(exePath: String): String
    private external fun nativeRunExe(exePath: String, maxSteps: Int): String
    private external fun nativeRunSelfTest(): String

    private external fun nativeBlitToSurface(surface: Surface, pointerX: Int, pointerY: Int): Boolean
    private external fun nativeGraphicsCreateWindow(title: String, x: Int, y: Int, width: Int, height: Int): Int
    private external fun nativeGraphicsMoveWindow(id: Int, x: Int, y: Int): Boolean
    private external fun nativeGraphicsResizeWindow(id: Int, width: Int, height: Int): Boolean
    private external fun nativeGraphicsBringToFront(id: Int): Boolean
    private external fun nativeGraphicsCloseWindow(id: Int): Boolean
    private external fun nativeGraphicsPushInput(type: Int, x: Int, y: Int, keyCode: Int)
}
