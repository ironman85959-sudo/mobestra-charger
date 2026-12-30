package com.neolab.zonebattle

import android.app.Activity
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.FrameLayout
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.*

/** C++ (app/src/main/cpp) me game ka logic aur drawing. */
object Native {
    init { System.loadLibrary("zonebattle") }
    external fun newGame()
    external fun surfaceCreated()
    external fun surfaceChanged(width: Int, height: Int)
    external fun drawFrame()
    external fun setMove(x: Float, z: Float)
    external fun setFiring(on: Boolean)
    external fun restart()
    external fun state(): Int
    external fun hp(): Int
    external fun radius(): Int
    external fun botCount(): Int
}

class NativeRenderer(private val hud: View) : GLSurfaceView.Renderer {
    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) = Native.surfaceCreated()
    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) = Native.surfaceChanged(width, height)
    override fun onDrawFrame(gl: GL10?) {
        Native.drawFrame()
        hud.postInvalidate()
    }
}

/** Joystick (bayein), FIRE (dayein) aur jankari. */
class Hud(context: Context) : View(context) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private var stickId = -1
    private var fireId = -1
    private var moveX = 0f
    private var moveZ = 0f
    private val unit get() = height / 10f

    override fun onDraw(canvas: Canvas) {
        val u = unit
        paint.textAlign = Paint.Align.CENTER
        paint.color = Color.argb(70, 0, 0, 0)
        canvas.drawCircle(u * 2.6f, height - u * 2.6f, u * 1.7f, paint)
        paint.color = Color.argb(190, 255, 255, 255)
        canvas.drawCircle(u * 2.6f + moveX * u, height - u * 2.6f + moveZ * u, u * 0.7f, paint)
        paint.color = Color.argb(200, 224, 36, 58)
        canvas.drawCircle(width - u * 2.6f, height - u * 2.6f, u * 1.3f, paint)
        paint.color = Color.WHITE
        paint.textSize = u * 0.6f
        paint.setShadowLayer(6f, 0f, 0f, Color.BLACK)
        canvas.drawText("FIRE", width - u * 2.6f, height - u * 2.4f, paint)
        canvas.drawText("HP ${Native.hp()}   Zone ${Native.radius()}m   Dushman ${Native.botCount()}", width / 2f, u, paint)
        val state = Native.state()
        if (state != 1) {
            paint.textSize = u * 1.2f
            val title = when (state) { 2 -> "VICTORY!"; 3 -> "Aap out ho gaye"; else -> "Mobestra Charger" }
            canvas.drawText(title, width / 2f, height * 0.4f, paint)
            paint.textSize = u * 0.6f
            canvas.drawText("Screen chhoo kar khelo", width / 2f, height * 0.55f, paint)
        }
        paint.clearShadowLayer()
    }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        val action = e.actionMasked
        val i = e.actionIndex
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            if (Native.state() != 1) { Native.restart(); return true }
            if (e.getX(i) < width / 2) stickId = e.getPointerId(i)
            else { fireId = e.getPointerId(i); Native.setFiring(true) }
        }
        val s = e.findPointerIndex(stickId)
        if (s >= 0) {
            val x = (e.getX(s) - unit * 2.6f) / (unit * 1.2f)
            val y = (e.getY(s) - (height - unit * 2.6f)) / (unit * 1.2f)
            val l = max(1f, hypot(x, y))
            moveX = x / l; moveZ = y / l
            Native.setMove(moveX, moveZ)
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_POINTER_UP) {
            val id = e.getPointerId(i)
            val all = action != MotionEvent.ACTION_POINTER_UP
            if (all || id == stickId) { stickId = -1; moveX = 0f; moveZ = 0f; Native.setMove(0f, 0f) }
            if (all || id == fireId) { fireId = -1; Native.setFiring(false) }
        }
        return true
    }
}

class MainActivity : Activity() {
    private lateinit var surface: GLSurfaceView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        Native.newGame()
        val hud = Hud(this)
        surface = GLSurfaceView(this)
        surface.setEGLContextClientVersion(2)
        surface.preserveEGLContextOnPause = true
        surface.setRenderer(NativeRenderer(hud))
        setContentView(FrameLayout(this).apply { addView(surface); addView(hud) })
    }

    override fun onPause() { super.onPause(); surface.onPause() }
    override fun onResume() { super.onResume(); surface.onResume() }
}
