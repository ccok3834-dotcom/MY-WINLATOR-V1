package com.mywinlator

import android.content.Context
import android.content.SharedPreferences

/**
 * Persistent app-wide settings including Low Memory Mode for mid-range devices (e.g. Snapdragon 665).
 */
class SettingsManager(context: Context) {
    private val prefs: SharedPreferences =
        context.getSharedPreferences("mywinlator_settings", Context.MODE_PRIVATE)

    var lowMemoryMode: Boolean
        get() = prefs.getBoolean(KEY_LOW_MEM, true)
        set(value) = prefs.edit().putBoolean(KEY_LOW_MEM, value).apply()

    var preferVulkan: Boolean
        get() = prefs.getBoolean(KEY_VULKAN, false)
        set(value) = prefs.edit().putBoolean(KEY_VULKAN, value).apply()

    var resolutionWidth: Int
        get() = prefs.getInt(KEY_WIDTH, 1280)
        set(value) = prefs.edit().putInt(KEY_WIDTH, value).apply()

    var resolutionHeight: Int
        get() = prefs.getInt(KEY_HEIGHT, 720)
        set(value) = prefs.edit().putInt(KEY_HEIGHT, value).apply()

    var fullscreenMode: Boolean
        get() = prefs.getBoolean(KEY_FULLSCREEN, true)
        set(value) = prefs.edit().putBoolean(KEY_FULLSCREEN, value).apply()

    fun effectiveMemoryLimitBytes(): Long {
        return if (lowMemoryMode) 128L * 1024L * 1024L else 512L * 1024L * 1024L
    }

    companion object {
        private const val KEY_LOW_MEM = "low_memory_mode"
        private const val KEY_VULKAN = "prefer_vulkan"
        private const val KEY_WIDTH = "resolution_width"
        private const val KEY_HEIGHT = "resolution_height"
        private const val KEY_FULLSCREEN = "fullscreen_mode"
    }
}
