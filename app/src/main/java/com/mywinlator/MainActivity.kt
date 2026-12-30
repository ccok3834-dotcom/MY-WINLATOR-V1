package com.mywinlator

import android.app.ActivityManager
import android.content.Intent
import android.os.Bundle
import android.widget.Button
import android.widget.TextView
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import com.google.android.material.switchmaterial.SwitchMaterial
import java.io.File

class MainActivity : AppCompatActivity() {

    private lateinit var settings: SettingsManager
    private lateinit var containers: ContainerManager
    private lateinit var fileManager: FileManager
    private val exeManager = ExeManager()

    private lateinit var tvStatus: TextView
    private lateinit var tvLogs: TextView
    private lateinit var tvMemoryInfo: TextView
    private lateinit var activeContainer: ContainerConfig
    private var selectedExe: File? = null

    private val pickExeLauncher = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            val driveC = containers.getDriveCDir(activeContainer.name)
            val imported = fileManager.importUriToDirectory(uri, driveC)
            if (imported != null) {
                selectedExe = imported
                val info = exeManager.inspect(imported)
                appendLog(
                    "Imported: ${imported.name} (${fileManager.formatSize(info.sizeBytes)})\n" +
                    "PE Valid: ${info.isValidPe} | ${info.summary}"
                )
            } else {
                Toast.makeText(this, "Failed to import EXE file", Toast.LENGTH_SHORT).show()
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        settings = SettingsManager(this)
        containers = ContainerManager(this)
        fileManager = FileManager(this)
        activeContainer = containers.ensureDefaultContainer()

        tvStatus = findViewById(R.id.tvEngineStatus)
        tvLogs = findViewById(R.id.tvLogs)
        tvMemoryInfo = findViewById(R.id.tvMemoryInfo)

        val switchLowMem = findViewById<SwitchMaterial>(R.id.switchLowMemory)
        switchLowMem.isChecked = settings.lowMemoryMode
        switchLowMem.setOnCheckedChangeListener { _, checked ->
            settings.lowMemoryMode = checked
            appendLog("Low Memory Mode: ${if (checked) "ON (128 MB limit)" else "OFF (512 MB limit)"}")
        }

        findViewById<Button>(R.id.btnInitEngine).setOnClickListener { initializeNativeEngine() }
        findViewById<Button>(R.id.btnSelfTest).setOnClickListener {
            val result = EmulatorBridge.runSelfTest()
            appendLog("Self-Test -> $result")
        }
        findViewById<Button>(R.id.btnPickExe).setOnClickListener {
            pickExeLauncher.launch(arrayOf("*/*"))
        }
        findViewById<Button>(R.id.btnRunExe).setOnClickListener {
            val exe = selectedExe
            if (exe == null) {
                Toast.makeText(this, "Select an EXE file first", Toast.LENGTH_SHORT).show()
            } else {
                val res = EmulatorBridge.runExe(exe.absolutePath, 1024)
                appendLog("Run ${exe.name} -> $res")
            }
        }
        findViewById<Button>(R.id.btnOpenDesktop).setOnClickListener {
            startActivity(Intent(this, DesktopActivity::class.java))
        }

        updateMemoryDisplay()
        refreshStatus()
    }

    override fun onDestroy() {
        super.onDestroy()
        EmulatorBridge.shutdownEngine()
    }

    private fun initializeNativeEngine() {
        val driveC = containers.getDriveCDir(activeContainer.name)
        val ok = EmulatorBridge.initEngine(
            containerRoot = driveC.absolutePath,
            memoryLimitBytes = settings.effectiveMemoryLimitBytes(),
            width = settings.resolutionWidth,
            height = settings.resolutionHeight,
            preferVulkan = settings.preferVulkan
        )
        appendLog(if (ok) "Engine initialized cleanly." else "Engine initialization failed.")
        refreshStatus()
    }

    private fun refreshStatus() {
        tvStatus.text = EmulatorBridge.getStatus()
    }

    private fun updateMemoryDisplay() {
        val am = getSystemService(ACTIVITY_SERVICE) as ActivityManager
        val mi = ActivityManager.MemoryInfo()
        am.getMemoryInfo(mi)
        val availMb = mi.availMem / (1024L * 1024L)
        val totalMb = mi.totalMem / (1024L * 1024L)
        tvMemoryInfo.text = "Host RAM: $availMb MB free / $totalMb MB total | Container: ${activeContainer.name}"
    }

    private fun appendLog(line: String) {
        val current = tvLogs.text.toString()
        tvLogs.text = "$line\n$current".take(3000)
    }
}
