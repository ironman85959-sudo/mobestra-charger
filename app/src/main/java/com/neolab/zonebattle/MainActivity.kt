package com.neolab.zonebattle

import android.app.Activity
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.FrameLayout
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okio.ByteString
import org.json.JSONObject
import java.util.concurrent.TimeUnit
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
    external fun setAim(yaw: Float)
    external fun restart()
    external fun state(): Int
    external fun hp(): Int
    external fun radius(): Int
    external fun botCount(): Int
    external fun joinWorld(walls: FloatArray, radius: Float)
    external fun snapshot(data: ByteArray)
    external fun netHp(): Int
    external fun netAlive(): Int
    external fun netRadius(): Int
}

/** Render par chalne wala server (server/ folder). Deploy ke baad URL milaayein. */
const val SERVER_URL = "wss://mobestra-charger-server.onrender.com"

enum class Mode { MENU, OFFLINE, CONNECTING, LOBBY, ONLINE, ENDED }

/** Server se connection. Saare field sirf main thread par badalte hain. */
class Online(private val surface: GLSurfaceView) {
    var mode = Mode.MENU
    var message = ""
    private var socket: WebSocket? = null
    private val main = Handler(Looper.getMainLooper())
    private val client = OkHttpClient.Builder()
        .connectTimeout(90, TimeUnit.SECONDS)   // free server ko jaagne me ~1 minute
        .readTimeout(90, TimeUnit.SECONDS)
        .pingInterval(20, TimeUnit.SECONDS)
        .build()
    private var x = 0f
    private var z = 0f
    private var fire = false
    private var aim = PI.toFloat()

    private val sender = object : Runnable {
        override fun run() {
            if (mode != Mode.ONLINE) return
            socket?.send(JSONObject().put("t", "in").put("x", x.toDouble()).put("z", z.toDouble()).put("f", fire).put("a", aim.toDouble()).toString())
            main.postDelayed(this, 66)
        }
    }

    fun input(moveX: Float, moveZ: Float, firing: Boolean, yaw: Float) { x = moveX; z = moveZ; fire = firing; aim = yaw }

    fun connect() {
        close()
        mode = Mode.CONNECTING
        message = "Server jaag raha hai, ruko..."
        socket = client.newWebSocket(Request.Builder().url(SERVER_URL).build(), object : WebSocketListener() {
            // purane socket ke sandesh chhod do
            private fun ui(ws: WebSocket, block: () -> Unit) { main.post { if (ws === socket) block() } }

            override fun onMessage(webSocket: WebSocket, text: String) = ui(webSocket) { handle(JSONObject(text)) }

            override fun onMessage(webSocket: WebSocket, bytes: ByteString) = ui(webSocket) {
                val data = bytes.toByteArray()
                surface.queueEvent { Native.snapshot(data) }
            }

            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) =
                ui(webSocket) { lost("Server se connect nahi hua") }

            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) =
                ui(webSocket) { lost(if (code == 1013) "Server full hai" else "Connection toot gaya") }
        })
    }

    private fun handle(m: JSONObject) {
        when (m.optString("t")) {
            "lobby" -> {
                mode = Mode.LOBBY
                message = "Lobby: ${m.optInt("players")} player, ${m.optInt("seconds")}s me shuru"
            }
            "welcome" -> {
                val list = m.getJSONArray("walls")
                val walls = FloatArray(list.length() * 3) { list.getJSONArray(it / 3).getDouble(it % 3).toFloat() }
                val radius = m.getDouble("map").toFloat()
                surface.queueEvent { Native.joinWorld(walls, radius) }
                mode = Mode.ONLINE
                main.post(sender)
            }
            "end" -> {
                val text = if (m.optBoolean("win")) "VICTORY!" else "Aap #${m.optInt("place")} rahe"
                close()
                mode = Mode.ENDED
                message = text
            }
        }
    }

    private fun lost(why: String) {
        if (mode == Mode.ENDED) return
        close()
        mode = Mode.ENDED
        message = why
    }

    fun close() {
        main.removeCallbacks(sender)
        socket?.close(1000, null)
        socket = null
        x = 0f; z = 0f; fire = false
    }

    fun leave() {
        if (mode == Mode.CONNECTING || mode == Mode.LOBBY || mode == Mode.ONLINE) lost("Match chhod diya")
    }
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
class Hud(context: Context, private val net: Online) : View(context) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private var stickId = -1
    private var fireId = -1
    private var moveX = 0f
    private var moveZ = 0f
    private var yaw = PI.toFloat()
    private var lookId = -1
    private var lookX = 0f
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
        when (net.mode) {
            Mode.OFFLINE -> {
                canvas.drawText("+", width / 2f, height / 2f, paint)
                canvas.drawText("HP ${Native.hp()}   Zone ${Native.radius()}m   Dushman ${Native.botCount()}", width / 2f, u, paint)
                val state = Native.state()
                if (state >= 2) title(canvas, if (state == 2) "VICTORY!" else "Aap out ho gaye", "Menu ke liye chhoo")
            }
            Mode.ONLINE -> {
                canvas.drawText("+", width / 2f, height / 2f, paint)
                canvas.drawText("HP ${Native.netHp()}   Zone ${Native.netRadius()}m   Bache ${Native.netAlive()}", width / 2f, u, paint)
            }
            Mode.MENU -> {
                title(canvas, "Mobestra Charger", "")
                paint.textSize = u * 0.8f
                canvas.drawText("ONLINE", width * 0.3f, height * 0.6f, paint)
                canvas.drawText("PRACTICE", width * 0.7f, height * 0.6f, paint)
            }
            Mode.CONNECTING, Mode.LOBBY -> title(canvas, "Lobby", net.message)
            Mode.ENDED -> title(canvas, net.message, "Menu ke liye chhoo")
        }
        paint.clearShadowLayer()
    }

    private fun title(canvas: Canvas, big: String, small: String) {
        paint.textSize = unit * 1.2f
        canvas.drawText(big, width / 2f, height * 0.35f, paint)
        paint.textSize = unit * 0.6f
        canvas.drawText(small, width / 2f, height * 0.5f, paint)
    }

    private fun releaseAll() {
        stickId = -1; fireId = -1; lookId = -1; moveX = 0f; moveZ = 0f
        Native.setMove(0f, 0f); Native.setFiring(false)
        net.input(0f, 0f, false, yaw)
    }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        val action = e.actionMasked
        val i = e.actionIndex
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            val playing = net.mode == Mode.ONLINE || (net.mode == Mode.OFFLINE && Native.state() < 2)
            if (!playing) {
                when {
                    net.mode == Mode.MENU && e.getX(i) < width / 2 -> net.connect()
                    net.mode == Mode.MENU -> { net.mode = Mode.OFFLINE; Native.restart() }
                    net.mode == Mode.ENDED || net.mode == Mode.OFFLINE -> {
                        net.mode = Mode.MENU
                        releaseAll()
                        Native.newGame()
                    }
                }
                return true
            }
            if (e.getX(i) < width / 2) stickId = e.getPointerId(i)
            else if (hypot(e.getX(i) - (width - unit * 2.6f), e.getY(i) - (height - unit * 2.6f)) < unit * 1.6f) {
                fireId = e.getPointerId(i); Native.setFiring(true)
                if (lookId < 0) { lookId = fireId; lookX = e.getX(i) }
            } else { lookId = e.getPointerId(i); lookX = e.getX(i) }
        }
        // ungli khiskao to camera ghoomta hai
        val l2 = e.findPointerIndex(lookId)
        if (l2 >= 0) {
            yaw -= (e.getX(l2) - lookX) / width * 4f
            lookX = e.getX(l2)
        }
        val s = e.findPointerIndex(stickId)
        if (s >= 0) {
            val x = (e.getX(s) - unit * 2.6f) / (unit * 1.2f)
            val y = (e.getY(s) - (height - unit * 2.6f)) / (unit * 1.2f)
            val l = max(1f, hypot(x, y))
            moveX = x / l; moveZ = y / l
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_POINTER_UP) {
            val id = e.getPointerId(i)
            val all = action != MotionEvent.ACTION_POINTER_UP
            if (all || id == stickId) { stickId = -1; moveX = 0f; moveZ = 0f }
            if (all || id == fireId) { fireId = -1; Native.setFiring(false) }
            if (all || id == lookId) lookId = -1
        }
        // joystick ki disha camera ke hisaab se duniya me badlo
        val worldX = -cos(yaw) * moveX - sin(yaw) * moveZ
        val worldZ = sin(yaw) * moveX - cos(yaw) * moveZ
        Native.setAim(yaw)
        Native.setMove(worldX, worldZ)
        net.input(worldX, worldZ, fireId >= 0, yaw)
        return true
    }
}

class MainActivity : Activity() {
    private lateinit var surface: GLSurfaceView
    private lateinit var net: Online

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        Native.newGame()
        Native.setAim(PI.toFloat())
        surface = GLSurfaceView(this)
        net = Online(surface)
        val hud = Hud(this, net)
        surface.setEGLContextClientVersion(2)
        surface.preserveEGLContextOnPause = true
        surface.setRenderer(NativeRenderer(hud))
        setContentView(FrameLayout(this).apply { addView(surface); addView(hud) })
    }

    override fun onPause() { super.onPause(); net.leave(); surface.onPause() }
    override fun onResume() { super.onResume(); surface.onResume() }
}
