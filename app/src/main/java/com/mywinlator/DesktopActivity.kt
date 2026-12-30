package com.mywinlator

import android.os.Bundle
import android.view.MotionEvent
import android.view.View
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

/**
 * Windows 11-style dark/blue Desktop Environment with Start Menu, Taskbar,
 * draggable window frame, Minimize/Maximize/Close controls, and virtual mouse pointer.
 */
class DesktopActivity : AppCompatActivity() {

    private lateinit var desktopSurface: FrameLayout
    private lateinit var startMenu: LinearLayout
    private lateinit var appWindow: LinearLayout
    private lateinit var tvWindowTitle: TextView
    private lateinit var tvWindowContent: TextView
    private lateinit var pointerView: View
    private lateinit var containers: ContainerManager

    private var isMaximized = false
    private var dX = 0f
    private var dY = 0f

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_desktop)
        enableImmersiveFullscreen()

        containers = ContainerManager(this)
        desktopSurface = findViewById(R.id.desktopSurface)
        startMenu = findViewById(R.id.startMenuPanel)
        appWindow = findViewById(R.id.virtualWindow)
        tvWindowTitle = findViewById(R.id.tvWindowTitle)
        tvWindowContent = findViewById(R.id.tvWindowContent)
        pointerView = findViewById(R.id.virtualMousePointer)

        // Start button toggles Start Menu
        findViewById<Button>(R.id.btnStartMenu).setOnClickListener {
            startMenu.visibility = if (startMenu.visibility == View.VISIBLE) View.GONE else View.VISIBLE
        }

        // Desktop icons / Start Menu shortcuts
        findViewById<Button>(R.id.iconMyComputer).setOnClickListener {
            openWindow("My Computer", "Drive C:\\ (Isolated Container)\nArchitecture: x86_64 -> ARM64\n" + EmulatorBridge.getStatus())
        }
        findViewById<Button>(R.id.iconFileExplorer).setOnClickListener {
            val active = containers.ensureDefaultContainer()
            val files = containers.getDriveCDir(active.name).list()?.joinToString("\n") ?: "(empty)"
            openWindow("File Explorer - C:\\", files)
        }
        findViewById<Button>(R.id.iconRecycleBin).setOnClickListener {
            openWindow("Recycle Bin", "Recycle Bin is empty.")
        }
        findViewById<Button>(R.id.iconSettings).setOnClickListener {
            openWindow("Settings & Control Panel", "Low Memory Mode: Active\nGraphics Backend: Software Fallback\nRoot Required: No")
        }
        findViewById<Button>(R.id.iconContainers).setOnClickListener {
            val list = containers.listContainers().joinToString("\n") {
                "• ${it.name} (${it.cpuArch}, ${it.width}x${it.height}, ${it.memoryLimitMb}MB)"
            }
            openWindow("Container Manager", list.ifBlank { "No containers found." })
        }

        // Window controls
        findViewById<Button>(R.id.btnWinMin).setOnClickListener {
            appWindow.visibility = View.GONE
        }
        findViewById<Button>(R.id.btnWinMax).setOnClickListener {
            isMaximized = !isMaximized
            val lp = appWindow.layoutParams as FrameLayout.LayoutParams
            if (isMaximized) {
                lp.width = FrameLayout.LayoutParams.MATCH_PARENT
                lp.height = FrameLayout.LayoutParams.MATCH_PARENT
                appWindow.x = 0f
                appWindow.y = 0f
            } else {
                lp.width = (resources.displayMetrics.density * 320).toInt()
                lp.height = (resources.displayMetrics.density * 220).toInt()
            }
            appWindow.layoutParams = lp
        }
        findViewById<Button>(R.id.btnWinClose).setOnClickListener {
            appWindow.visibility = View.GONE
        }

        findViewById<Button>(R.id.btnExitDesktop).setOnClickListener {
            finish()
        }

        // Virtual keyboard toggle notification
        findViewById<Button>(R.id.btnVirtualKeyboard).setOnClickListener {
            Toast.makeText(this, "Virtual Keyboard ready for focused input", Toast.LENGTH_SHORT).show()
        }

        // Draggable window titlebar
        findViewById<View>(R.id.windowTitleBar).setOnTouchListener { _, event ->
            if (isMaximized) return@setOnTouchListener false
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    dX = appWindow.x - event.rawX
                    dY = appWindow.y - event.rawY
                }
                MotionEvent.ACTION_MOVE -> {
                    appWindow.x = event.rawX + dX
                    appWindow.y = event.rawY + dY
                }
            }
            true
        }

        // Move virtual mouse pointer on desktop touch
        desktopSurface.setOnTouchListener { _, event ->
            if (event.actionMasked == MotionEvent.ACTION_DOWN || event.actionMasked == MotionEvent.ACTION_MOVE) {
                pointerView.x = event.x
                pointerView.y = event.y
            }
            false
        }
    }

    private fun openWindow(title: String, content: String) {
        startMenu.visibility = View.GONE
        tvWindowTitle.text = title
        tvWindowContent.text = content
        appWindow.visibility = View.VISIBLE
    }

    private fun enableImmersiveFullscreen() {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.hide(WindowInsetsCompat.Type.systemBars())
        controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }
}
