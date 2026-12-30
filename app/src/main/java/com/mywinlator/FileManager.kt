package com.mywinlator

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import java.io.File
import java.io.FileOutputStream

/**
 * Handles copying user-selected files safely into the isolated app container
 * via Android Storage Access Framework (no root required).
 */
class FileManager(private val context: Context) {
    fun importUriToDirectory(uri: Uri, targetDir: File): File? {
        targetDir.mkdirs()
        val displayName = queryDisplayName(uri) ?: "imported.exe"
        val safeName = displayName.replace(Regex("[^a-zA-Z0-9._-]"), "_")
        val destFile = File(targetDir, safeName)
        return try {
            context.contentResolver.openInputStream(uri)?.use { input ->
                FileOutputStream(destFile).use { output ->
                    input.copyTo(output)
                }
            } ?: return null
            destFile
        } catch (_: Exception) {
            null
        }
    }

    fun listFiles(dir: File): List<File> {
        return dir.listFiles()?.sortedBy { it.name.lowercase() } ?: emptyList()
    }

    fun formatSize(bytes: Long): String {
        return when {
            bytes < 1024L -> "$bytes B"
            bytes < 1024L * 1024L -> String.format("%.1f KB", bytes / 1024.0)
            else -> String.format("%.2f MB", bytes / (1024.0 * 1024.0))
        }
    }

    fun clearCache(context: Context): Long {
        var deleted = 0L
        context.cacheDir.walkBottomUp().forEach {
            if (it != context.cacheDir && it.isFile) {
                deleted += it.length()
                it.delete()
            }
        }
        return deleted
    }

    private fun queryDisplayName(uri: Uri): String? {
        return try {
            context.contentResolver.query(uri, null, null, null, null)?.use { cursor ->
                val idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (idx >= 0 && cursor.moveToFirst()) cursor.getString(idx) else null
            }
        } catch (_: Exception) {
            null
        }
    }
}
