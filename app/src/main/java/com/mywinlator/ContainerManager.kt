package com.mywinlator

import android.content.Context
import org.json.JSONObject
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

data class ContainerConfig(
    val name: String,
    val cpuArch: String = "x86_64",
    val width: Int = 1280,
    val height: Int = 720,
    val graphicsBackend: String = "Software",
    val memoryLimitMb: Int = 256,
    val windowsVersion: String = "Windows 11 Compatibility Profile",
    val sharedFolder: String = ""
)

/**
 * Isolated runtime container manager. Each container has its own drive_c directory,
 * metadata JSON, backup/restore ZIP support, and delete support.
 */
class ContainerManager(private val context: Context) {
    private val containersRoot = File(context.filesDir, "containers").apply { mkdirs() }

    fun listContainers(): List<ContainerConfig> {
        val dirs = containersRoot.listFiles { f -> f.isDirectory } ?: return emptyList()
        return dirs.mapNotNull { loadConfig(it) }.sortedBy { it.name }
    }

    fun getContainerDir(name: String): File = File(containersRoot, sanitize(name))

    fun getDriveCDir(name: String): File = File(getContainerDir(name), "drive_c").apply { mkdirs() }

    fun createOrUpdateContainer(config: ContainerConfig): ContainerConfig {
        val dir = getContainerDir(config.name)
        val driveC = File(dir, "drive_c")
        File(driveC, "windows/system32").mkdirs()
        File(driveC, "Program Files").mkdirs()
        File(driveC, "Users/Public").mkdirs()
        File(dir, "shared").mkdirs()
        saveConfig(dir, config)
        return config
    }

    fun ensureDefaultContainer(): ContainerConfig {
        val existing = listContainers()
        if (existing.isNotEmpty()) return existing.first()
        return createOrUpdateContainer(
            ContainerConfig(
                name = "Default_Win11",
                cpuArch = "x86_64",
                width = 1280,
                height = 720,
                graphicsBackend = "Software",
                memoryLimitMb = 128,
                sharedFolder = File(getContainerDir("Default_Win11"), "shared").absolutePath
            )
        )
    }

    fun deleteContainer(name: String): Boolean {
        val dir = getContainerDir(name)
        return dir.exists() && dir.deleteRecursively()
    }

    fun backupContainer(name: String, destZip: File): Boolean {
        val srcDir = getContainerDir(name)
        if (!srcDir.exists()) return false
        return try {
            ZipOutputStream(FileOutputStream(destZip)).use { zos ->
                srcDir.walkTopDown().filter { it.isFile }.forEach { file ->
                    val entryName = srcDir.toURI().relativize(file.toURI()).path
                    zos.putNextEntry(ZipEntry(entryName))
                    FileInputStream(file).use { it.copyTo(zos) }
                    zos.closeEntry()
                }
            }
            true
        } catch (_: Exception) {
            false
        }
    }

    fun restoreContainer(name: String, srcZip: File): Boolean {
        if (!srcZip.exists()) return false
        val targetDir = getContainerDir(name).apply { mkdirs() }
        val canonicalRoot = targetDir.canonicalPath
        return try {
            ZipInputStream(FileInputStream(srcZip)).use { zis ->
                var entry = zis.nextEntry
                while (entry != null) {
                    val outFile = File(targetDir, entry.name)
                    // Protect against Zip Slip path traversal
                    if (!outFile.canonicalPath.startsWith(canonicalRoot + File.separator)) {
                        return false
                    }
                    if (entry.isDirectory) {
                        outFile.mkdirs()
                    } else {
                        outFile.parentFile?.mkdirs()
                        FileOutputStream(outFile).use { zis.copyTo(it) }
                    }
                    zis.closeEntry()
                    entry = zis.nextEntry
                }
            }
            true
        } catch (_: Exception) {
            false
        }
    }

    private fun saveConfig(dir: File, config: ContainerConfig) {
        val json = JSONObject().apply {
            put("name", config.name)
            put("cpuArch", config.cpuArch)
            put("width", config.width)
            put("height", config.height)
            put("graphicsBackend", config.graphicsBackend)
            put("memoryLimitMb", config.memoryLimitMb)
            put("windowsVersion", config.windowsVersion)
            put("sharedFolder", config.sharedFolder)
        }
        File(dir, "container.json").writeText(json.toString(2))
    }

    private fun loadConfig(dir: File): ContainerConfig? {
        val file = File(dir, "container.json")
        if (!file.exists()) return null
        return try {
            val j = JSONObject(file.readText())
            ContainerConfig(
                name = j.optString("name", dir.name),
                cpuArch = j.optString("cpuArch", "x86_64"),
                width = j.optInt("width", 1280),
                height = j.optInt("height", 720),
                graphicsBackend = j.optString("graphicsBackend", "Software"),
                memoryLimitMb = j.optInt("memoryLimitMb", 128),
                windowsVersion = j.optString("windowsVersion", "Windows 11 Compatibility Profile"),
                sharedFolder = j.optString("sharedFolder", File(dir, "shared").absolutePath)
            )
        } catch (_: Exception) {
            null
        }
    }

    private fun sanitize(name: String): String = name.replace(Regex("[^a-zA-Z0-9._-]"), "_")
}
