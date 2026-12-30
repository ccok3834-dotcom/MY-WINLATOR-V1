package com.mywinlator

import java.io.File

data class ExeInfo(
    val file: File,
    val sizeBytes: Long,
    val isValidPe: Boolean,
    val architecture: String,
    val summary: String
)

/**
 * Inspects Windows EXE files using the native C PE32/PE32+ parser via EmulatorBridge.
 */
class ExeManager {
    fun inspect(file: File): ExeInfo {
        if (!file.exists() || !file.isFile) {
            return ExeInfo(file, 0, false, "Unknown", "File not found")
        }
        val raw = EmulatorBridge.inspectExe(file.absolutePath)
        return if (raw.startsWith("VALID|")) {
            val parts = raw.split("|").drop(1).associate {
                val kv = it.split("=", limit = 2)
                kv[0] to (kv.getOrNull(1) ?: "")
            }
            val arch = parts["arch"] ?: "Unknown"
            val summary = "Arch: $arch | Sections: ${parts["sections"]} | Imports: ${parts["imports"]} | Entry: ${parts["entry"]}"
            ExeInfo(file, file.length(), true, arch, summary)
        } else {
            val reason = raw.removePrefix("INVALID|").ifBlank { "Unsupported or invalid PE file" }
            ExeInfo(file, file.length(), false, "Unsupported", reason)
        }
    }

    fun delete(file: File): Boolean = file.exists() && file.delete()
}
