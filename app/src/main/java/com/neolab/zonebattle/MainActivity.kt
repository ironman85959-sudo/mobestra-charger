package com.neolab.zonebattle

import android.app.Activity
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.opengl.GLES20
import android.opengl.GLSurfaceView
import android.opengl.Matrix
import android.os.Bundle
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.FrameLayout
import java.nio.ByteBuffer
import java.nio.ByteOrder
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.*
import kotlin.random.Random

class Unit3(var x: Float, var z: Float, var hp: Float, var angle: Float = 0f, var cool: Float = 1f)
class Shot(var x: Float, var z: Float, val vx: Float, val vz: Float, val mine: Boolean, var life: Float = 1.1f)
class Wall(val x: Float, val z: Float, val size: Float)

/** Game ka poora logic; sirf GL thread se chalta hai. */
class Game {
    @Volatile var moveX = 0f
    @Volatile var moveZ = 0f
    @Volatile var firing = false
    @Volatile var restart = false
    @Volatile var state = 0 // 0 shuru, 1 chal raha, 2 jeet, 3 haar

    var me = Unit3(0f, 0f, 100f)
    val bots = ArrayList<Unit3>()
    val shots = ArrayList<Shot>()
    var radius = 55f
    val walls = List(26) { i ->
        val a = i * 2.4f
        val r = 8f + (i * 7) % 46
        Wall(cos(a) * r, sin(a) * r, 2f + i % 3)
    }

    private fun reset() {
        me = Unit3(0f, 0f, 100f)
        shots.clear(); bots.clear(); radius = 55f
        for (i in 0 until 9) {
            val a = i / 9f * 6.283f
            bots.add(Unit3(cos(a) * 30, sin(a) * 30, 60f, cool = 1f + Random.nextFloat()))
        }
    }

    private fun inWall(x: Float, z: Float, pad: Float) =
        walls.any { abs(x - it.x) < it.size / 2 + pad && abs(z - it.z) < it.size / 2 + pad }

    private fun move(u: Unit3, dx: Float, dz: Float) {
        if (hypot(u.x + dx, u.z) < 59 && !inWall(u.x + dx, u.z, 0.4f)) u.x += dx
        if (hypot(u.x, u.z + dz) < 59 && !inWall(u.x, u.z + dz, 0.4f)) u.z += dz
    }

    private fun shoot(u: Unit3, angle: Float, mine: Boolean) {
        shots.add(Shot(u.x + sin(angle), u.z + cos(angle), sin(angle) * 38, cos(angle) * 38, mine))
    }

    fun update(dt: Float) {
        if (restart) { restart = false; reset(); state = 1 }
        if (state != 1) return
        val len = hypot(moveX, moveZ)
        if (len > 0.1f) {
            val k = 8f * dt / max(1f, len)
            move(me, moveX * k, moveZ * k)
            me.angle = atan2(moveX, moveZ)
        }
        me.cool -= dt
        if (firing && me.cool <= 0) {
            bots.filter { hypot(it.x - me.x, it.z - me.z) < 28 }
                .minByOrNull { hypot(it.x - me.x, it.z - me.z) }
                ?.let { me.angle = atan2(it.x - me.x, it.z - me.z) }
            shoot(me, me.angle, true)
            me.cool = 0.25f
        }
        radius = max(8f, radius - dt * 0.7f)
        if (hypot(me.x, me.z) > radius) me.hp -= 7 * dt
        for (b in bots) {
            val d = hypot(me.x - b.x, me.z - b.z)
            val outside = hypot(b.x, b.z) > radius - 2
            b.angle = if (outside) atan2(-b.x, -b.z) else atan2(me.x - b.x, me.z - b.z)
            if (d > 11 || outside) move(b, sin(b.angle) * 3.4f * dt, cos(b.angle) * 3.4f * dt)
            b.cool -= dt
            if (d < 20 && b.cool <= 0) {
                shoot(b, atan2(me.x - b.x, me.z - b.z) + (Random.nextFloat() - 0.5f) * 0.18f, false)
                b.cool = 1.3f + Random.nextFloat()
            }
            if (hypot(b.x, b.z) > radius) b.hp -= 7 * dt
        }
        val it = shots.iterator()
        while (it.hasNext()) {
            val s = it.next()
            s.life -= dt; s.x += s.vx * dt; s.z += s.vz * dt
            var hit = inWall(s.x, s.z, 0f)
            if (!hit && s.mine) bots.firstOrNull { b -> hypot(s.x - b.x, s.z - b.z) < 0.8f }?.let { b -> b.hp -= 20; hit = true }
            if (!hit && !s.mine && hypot(s.x - me.x, s.z - me.z) < 0.7f) { me.hp -= 8; hit = true }
            if (hit || s.life <= 0) it.remove()
        }
        bots.removeAll { b -> b.hp <= 0 }
        if (me.hp <= 0) state = 3 else if (bots.isEmpty()) state = 2
    }
}

/** Halka OpenGL ES 2 renderer: sab kuch rangeen dibbon se (3GB phone ke liye). */
class Renderer3D(private val game: Game, private val hud: View) : GLSurfaceView.Renderer {
    private var program = 0
    private var last = 0L
    private val view = FloatArray(16)
    private val projection = FloatArray(16)
    private val viewProjection = FloatArray(16)
    private val model = FloatArray(16)
    private val mvp = FloatArray(16)

    // har face: 2 triangle; shade se 3D lagta hai
    private val faces = arrayOf(
        floatArrayOf(-1f, 1f, -1f, -1f, 1f, 1f, 1f, 1f, 1f, 1f, 1f, -1f),
        floatArrayOf(-1f, -1f, 1f, 1f, -1f, 1f, 1f, 1f, 1f, -1f, 1f, 1f),
        floatArrayOf(-1f, -1f, -1f, -1f, -1f, 1f, -1f, 1f, 1f, -1f, 1f, -1f),
        floatArrayOf(1f, -1f, 1f, 1f, -1f, -1f, 1f, 1f, -1f, 1f, 1f, 1f)
    )
    private val shades = floatArrayOf(1f, 0.78f, 0.6f, 0.68f)
    private val cube = ByteBuffer.allocateDirect(4 * 6 * 3 * 4).order(ByteOrder.nativeOrder()).asFloatBuffer().apply {
        for (f in faces) for (i in intArrayOf(0, 1, 2, 0, 2, 3)) put(floatArrayOf(f[i * 3] / 2, f[i * 3 + 1] / 2, f[i * 3 + 2] / 2))
        position(0)
    }

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        fun shader(type: Int, code: String) = GLES20.glCreateShader(type).also {
            GLES20.glShaderSource(it, code); GLES20.glCompileShader(it)
        }
        program = GLES20.glCreateProgram()
        GLES20.glAttachShader(program, shader(GLES20.GL_VERTEX_SHADER, "uniform mat4 m; attribute vec3 p; void main(){gl_Position=m*vec4(p,1.0);}"))
        GLES20.glAttachShader(program, shader(GLES20.GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 c; void main(){gl_FragColor=c;}"))
        GLES20.glLinkProgram(program)
        GLES20.glEnable(GLES20.GL_DEPTH_TEST)
        GLES20.glClearColor(0.53f, 0.77f, 1f, 1f)
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        GLES20.glViewport(0, 0, width, height)
        Matrix.perspectiveM(projection, 0, 55f, width.toFloat() / height, 0.5f, 200f)
    }

    private fun box(x: Float, y: Float, z: Float, w: Float, h: Float, d: Float, color: Int, angle: Float = 0f) {
        Matrix.setIdentityM(model, 0)
        Matrix.translateM(model, 0, x, y, z)
        Matrix.rotateM(model, 0, Math.toDegrees(angle.toDouble()).toFloat(), 0f, 1f, 0f)
        Matrix.scaleM(model, 0, w, h, d)
        Matrix.multiplyMM(mvp, 0, viewProjection, 0, model, 0)
        GLES20.glUniformMatrix4fv(GLES20.glGetUniformLocation(program, "m"), 1, false, mvp, 0)
        val c = GLES20.glGetUniformLocation(program, "c")
        for (i in 0 until 4) {
            val s = shades[i] / 255f
            GLES20.glUniform4f(c, Color.red(color) * s, Color.green(color) * s, Color.blue(color) * s, 1f)
            GLES20.glDrawArrays(GLES20.GL_TRIANGLES, i * 6, 6)
        }
    }

    private fun soldier(u: Unit3, shirt: Int) {
        fun part(dx: Float, y: Float, dz: Float, w: Float, h: Float, d: Float, color: Int) {
            val s = sin(u.angle); val c = cos(u.angle)
            box(u.x + dx * c + dz * s, y, u.z - dx * s + dz * c, w, h, d, color, u.angle)
        }
        part(0f, 1.1f, 0f, 0.9f, 1f, 0.6f, shirt)
        part(0f, 1.95f, 0f, 0.6f, 0.6f, 0.6f, 0xFFF1C7A0.toInt())
        part(-0.23f, 0.35f, 0f, 0.28f, 0.7f, 0.3f, 0xFF222A3A.toInt())
        part(0.23f, 0.35f, 0f, 0.28f, 0.7f, 0.3f, 0xFF222A3A.toInt())
        part(0.45f, 1.15f, 0.55f, 0.16f, 0.16f, 1.1f, 0xFF111111.toInt())
    }

    override fun onDrawFrame(gl: GL10?) {
        val now = System.nanoTime()
        val dt = if (last == 0L) 0f else min(0.05f, (now - last) / 1e9f)
        last = now
        game.update(dt)
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT or GLES20.GL_DEPTH_BUFFER_BIT)
        GLES20.glUseProgram(program)
        val p = GLES20.glGetAttribLocation(program, "p")
        GLES20.glEnableVertexAttribArray(p)
        GLES20.glVertexAttribPointer(p, 3, GLES20.GL_FLOAT, false, 0, cube)
        val me = game.me
        Matrix.setLookAtM(view, 0, me.x, 14f, me.z + 13, me.x, 0f, me.z - 2, 0f, 1f, 0f)
        Matrix.multiplyMM(viewProjection, 0, projection, 0, view, 0)
        box(0f, -0.5f, 0f, 120f, 1f, 120f, 0xFF4F9D55.toInt())
        for (w in game.walls) box(w.x, 1.3f, w.z, w.size, 2.6f, w.size, 0xFFB9815A.toInt())
        for (i in 0 until 72) {
            val a = i / 72f * 6.283f
            box(cos(a) * game.radius, 1.5f, sin(a) * game.radius, 0.25f, 3f, 0.25f, 0xFF2AA8FF.toInt())
        }
        soldier(me, 0xFFFFB703.toInt())
        for (b in game.bots) soldier(b, 0xFFD62839.toInt())
        for (s in game.shots) box(s.x, 1.15f, s.z, 0.25f, 0.25f, 0.25f, if (s.mine) 0xFFFFF176.toInt() else 0xFFFF5252.toInt())
        hud.postInvalidate()
    }
}

/** Joystick (bayein), FIRE (dayein) aur jankari. */
class Hud(context: Context, private val game: Game) : View(context) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private var stickId = -1
    private var fireId = -1
    private val unit get() = height / 10f

    override fun onDraw(canvas: Canvas) {
        val u = unit
        paint.textAlign = Paint.Align.CENTER
        paint.color = Color.argb(70, 0, 0, 0)
        canvas.drawCircle(u * 2.6f, height - u * 2.6f, u * 1.7f, paint)
        paint.color = Color.argb(190, 255, 255, 255)
        canvas.drawCircle(u * 2.6f + game.moveX * u, height - u * 2.6f + game.moveZ * u, u * 0.7f, paint)
        paint.color = Color.argb(200, 224, 36, 58)
        canvas.drawCircle(width - u * 2.6f, height - u * 2.6f, u * 1.3f, paint)
        paint.color = Color.WHITE
        paint.textSize = u * 0.6f
        paint.setShadowLayer(6f, 0f, 0f, Color.BLACK)
        canvas.drawText("FIRE", width - u * 2.6f, height - u * 2.4f, paint)
        canvas.drawText("HP ${max(0, game.me.hp.toInt())}   Zone ${game.radius.toInt()}m   Dushman ${game.bots.size}", width / 2f, u, paint)
        if (game.state != 1) {
            paint.textSize = u * 1.2f
            val title = when (game.state) { 2 -> "VICTORY!"; 3 -> "Aap out ho gaye"; else -> "Zone Battle 3D" }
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
            if (game.state != 1) { game.restart = true; return true }
            if (e.getX(i) < width / 2) stickId = e.getPointerId(i)
            else { fireId = e.getPointerId(i); game.firing = true }
        }
        val s = e.findPointerIndex(stickId)
        if (s >= 0) {
            val x = (e.getX(s) - unit * 2.6f) / (unit * 1.2f)
            val y = (e.getY(s) - (height - unit * 2.6f)) / (unit * 1.2f)
            val l = max(1f, hypot(x, y))
            game.moveX = x / l; game.moveZ = y / l
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_POINTER_UP) {
            val id = e.getPointerId(i)
            val all = action != MotionEvent.ACTION_POINTER_UP
            if (all || id == stickId) { stickId = -1; game.moveX = 0f; game.moveZ = 0f }
            if (all || id == fireId) { fireId = -1; game.firing = false }
        }
        return true
    }
}

class MainActivity : Activity() {
    private lateinit var surface: GLSurfaceView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val game = Game()
        val hud = Hud(this, game)
        surface = GLSurfaceView(this)
        surface.setEGLContextClientVersion(2)
        surface.preserveEGLContextOnPause = true
        surface.setRenderer(Renderer3D(game, hud))
        setContentView(FrameLayout(this).apply { addView(surface); addView(hud) })
    }

    override fun onPause() { super.onPause(); surface.onPause() }
    override fun onResume() { super.onResume(); surface.onResume() }
}
