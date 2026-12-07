package com.example.dungeonduel

import android.app.Activity
import android.graphics.Color
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.view.Gravity
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

object NativeLib {
    init { System.loadLibrary("game") }
    external fun surfaceCreated()
    external fun resize(w: Int, h: Int)
    external fun draw()
    external fun action(a: Int): String
    external fun hud(): String
}

class MainActivity : Activity() {
    private lateinit var hudView: TextView
    private lateinit var logView: TextView
    private val lines = mutableListOf("A wild Slime appears!")

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.parseColor("#15151f"))
        }

        val gl = GLSurfaceView(this).apply {
            setEGLContextClientVersion(2)
            setEGLConfigChooser(8, 8, 8, 8, 16, 0)
            setRenderer(object : GLSurfaceView.Renderer {
                override fun onSurfaceCreated(g: GL10?, c: EGLConfig?) = NativeLib.surfaceCreated()
                override fun onSurfaceChanged(g: GL10?, w: Int, h: Int) = NativeLib.resize(w, h)
                override fun onDrawFrame(g: GL10?) = NativeLib.draw()
            })
        }
        root.addView(gl, LinearLayout.LayoutParams(MATCH_PARENT, 0, 1.3f))

        hudView = TextView(this).apply {
            setTextColor(Color.WHITE); textSize = 15f
            gravity = Gravity.CENTER; setPadding(24, 16, 24, 8)
        }
        logView = TextView(this).apply {
            setTextColor(Color.parseColor("#cccccc")); textSize = 14f
            minLines = 5; setPadding(32, 8, 32, 8)
        }
        root.addView(hudView, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        root.addView(logView, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        root.addView(row("Attack" to 1, "Heavy Strike" to 2))
        root.addView(row("Potion" to 3, "Run" to 4))
        root.addView(row("New Game" to 9))

        setContentView(root)
        refresh()
    }

    private fun row(vararg items: Pair<String, Int>): LinearLayout {
        val r = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        for ((label, code) in items) {
            val b = Button(this).apply {
                text = label
                setOnClickListener {
                    val msg = NativeLib.action(code)
                    if (msg.isNotEmpty()) {
                        lines.addAll(msg.split("\n"))
                        while (lines.size > 5) lines.removeAt(0)
                    }
                    refresh()
                }
            }
            r.addView(b, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
        }
        return r
    }

    private fun refresh() {
        hudView.text = NativeLib.hud()
        logView.text = lines.joinToString("\n")
    }
}
