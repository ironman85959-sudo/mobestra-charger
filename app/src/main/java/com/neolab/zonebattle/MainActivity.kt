package com.neolab.zonebattle

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.opengl.GLSurfaceView
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.InputFilter
import android.text.InputType
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.Button
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okio.ByteString
import org.json.JSONArray
import org.json.JSONObject
import java.util.concurrent.TimeUnit
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.sin

/** C++ (app/src/main/cpp) me game ka logic aur drawing. */
object Native {
    init { System.loadLibrary("zonebattle") }
    external fun loadModels(data: ByteArray)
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
    external fun joinWorld(crates: FloatArray, houses: FloatArray, radius: Float)
    external fun snapshot(data: ByteArray)
    external fun netHp(): Int
    external fun netAlive(): Int
    external fun netRadius(): Int
    external fun weapon(): Int
    external fun ammo(): Int
}

/** Render par chalne wala server (server/ folder). */
const val SERVER_URL = "wss://mobestra-charger-server.onrender.com"

enum class Mode { MENU, OFFLINE, CONNECTING, LOBBY, ONLINE, ENDED }

class NativeRenderer(private val hud: View) : GLSurfaceView.Renderer {
    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) = Native.surfaceCreated()
    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) = Native.surfaceChanged(width, height)
    override fun onDrawFrame(gl: GL10?) {
        Native.drawFrame()
        hud.postInvalidate()
    }
}

/** Server se connection. Saare field sirf main thread par badalte hain. */
class Online(private val surface: GLSurfaceView, private val changed: () -> Unit) {
    var mode = Mode.MENU
    var message = ""
    var code = ""
    var host = false
    var players = 0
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
            socket?.send(JSONObject().put("t", "in").put("x", x.toDouble()).put("z", z.toDouble())
                .put("f", fire).put("a", aim.toDouble()).toString())
            main.postDelayed(this, 66)
        }
    }

    fun input(moveX: Float, moveZ: Float, firing: Boolean, yaw: Float) { x = moveX; z = moveZ; fire = firing; aim = yaw }

    fun show(next: Mode, text: String = "") {
        mode = next
        message = text
        changed()
    }

    /** how: "quick", "create" ya "code" */
    fun connect(how: String, room: String = "") {
        close()
        code = ""; host = false; players = 0
        show(Mode.CONNECTING, "Server jaag raha hai, 1 minute tak lag sakta hai...")
        socket = client.newWebSocket(Request.Builder().url(SERVER_URL).build(), object : WebSocketListener() {
            // purane socket ke sandesh chhod do
            private fun ui(ws: WebSocket, block: () -> Unit) { main.post { if (ws === socket) block() } }

            override fun onOpen(webSocket: WebSocket, response: Response) {
                webSocket.send(JSONObject().put("t", "join").put("mode", how).put("code", room).toString())
            }

            override fun onMessage(webSocket: WebSocket, text: String) = ui(webSocket) { handle(JSONObject(text)) }

            override fun onMessage(webSocket: WebSocket, bytes: ByteString) = ui(webSocket) {
                val data = bytes.toByteArray()
                surface.queueEvent { Native.snapshot(data) }
            }

            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) =
                ui(webSocket) { end("Server se connect nahi hua") }

            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) =
                ui(webSocket) { end(if (code == 1013) "Server full hai" else "Connection band ho gaya") }
        })
    }

    fun startMatch() { socket?.send("{\"t\":\"start\"}") }

    private fun numbers(list: JSONArray, each: Int) =
        FloatArray(list.length() * each) { list.getJSONArray(it / each).getDouble(it % each).toFloat() }

    private fun handle(m: JSONObject) {
        when (m.optString("t")) {
            "lobby" -> {
                players = m.optInt("players")
                code = if (m.isNull("code")) "" else m.optString("code")
                host = m.optBoolean("host")
                show(Mode.LOBBY, if (code.isEmpty()) "$players player. ${m.optInt("seconds")}s me shuru" else "$players / 8 dost aa gaye")
            }
            "welcome" -> {
                val crates = numbers(m.getJSONArray("walls"), 3)
                val houses = numbers(m.getJSONArray("houses"), 2)
                val radius = m.getDouble("map").toFloat()
                surface.queueEvent { Native.joinWorld(crates, houses, radius) }
                show(Mode.ONLINE)
                main.post(sender)
            }
            "error" -> end(m.optString("msg"))
            "end" -> end(if (m.optBoolean("win")) "VICTORY!" else "Aap #${m.optInt("place")} rahe")
        }
    }

    fun end(why: String) {
        if (mode == Mode.ENDED || mode == Mode.MENU) return
        close()
        show(Mode.ENDED, why)
    }

    fun close() {
        main.removeCallbacks(sender)
        socket?.close(1000, null)
        socket = null
        x = 0f; z = 0f; fire = false
    }

    fun leave() {
        if (mode == Mode.CONNECTING || mode == Mode.LOBBY || mode == Mode.ONLINE) end("Match chhod diya")
    }
}

/** Match ke dauraan: joystick, FIRE, dekhne ke liye swipe, HP aur ammo. */
class Hud(context: Context, private val net: Online) : View(context) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD }
    private val bar = RectF()
    private var stickId = -1
    private var fireId = -1
    private var lookId = -1
    private var stickX = 0f
    private var stickY = 0f
    private var lookX = 0f
    private var moveX = 0f
    private var moveZ = 0f
    private var yaw = PI.toFloat()

    private val unit get() = height / 10f
    private val playing get() = net.mode == Mode.ONLINE || (net.mode == Mode.OFFLINE && Native.state() == 1)

    override fun onDraw(canvas: Canvas) {
        if (net.mode != Mode.ONLINE && net.mode != Mode.OFFLINE) return
        val offline = net.mode == Mode.OFFLINE
        // practice khatam: main screen par result dikhao
        if (offline && Native.state() >= 2) {
            val text = if (Native.state() == 2) "VICTORY!" else "Aap out ho gaye"
            post { if (net.mode == Mode.OFFLINE) { releaseAll(); net.show(Mode.ENDED, text) } }
            return
        }
        val u = unit
        paint.style = Paint.Style.FILL
        paint.color = 0x55FFFFFF
        val cx = if (stickId >= 0) stickX else u * 2.4f
        val cy = if (stickId >= 0) stickY else height - u * 2.6f
        canvas.drawCircle(cx, cy, u * 1.5f, paint)
        canvas.drawCircle(cx + moveX * u, cy + moveZ * u, u * 0.6f, paint)
        paint.color = if (fireId >= 0) 0xCCFF3030.toInt() else 0x88FF3030.toInt()
        canvas.drawCircle(width - u * 2.6f, height - u * 2.6f, u * 1.1f, paint)

        val hp = if (offline) Native.hp() else Native.netHp()
        paint.color = 0x88000000.toInt()
        bar.set(width / 2f - u * 2.5f, height - u * 0.9f, width / 2f + u * 2.5f, height - u * 0.4f)
        canvas.drawRoundRect(bar, u * 0.2f, u * 0.2f, paint)
        paint.color = if (hp > 35) 0xFF38C172.toInt() else 0xFFE3342F.toInt()
        bar.right = bar.left + u * 5f * hp.coerceIn(0, 100) / 100f
        canvas.drawRoundRect(bar, u * 0.2f, u * 0.2f, paint)

        paint.color = Color.WHITE
        paint.setShadowLayer(4f, 0f, 2f, Color.BLACK)
        paint.textSize = u * 0.45f
        val gun = arrayOf("PISTOL", "RIFLE", "SHOTGUN")[Native.weapon().coerceIn(0, 2)]
        canvas.drawText("$gun  ${Native.ammo()}", width / 2f, height - u * 1.15f, paint)
        val zone = if (offline) Native.radius() else Native.netRadius()
        val left = if (offline) "Dushman ${Native.botCount()}" else "Bache ${Native.netAlive()}"
        canvas.drawText("Zone ${zone}m   $left", width / 2f, u * 0.8f, paint)
        canvas.drawText("+", width / 2f, height / 2f, paint)
        canvas.drawText("FIRE", width - u * 2.6f, height - u * 2.45f, paint)
        canvas.drawText("✕", u * 0.7f, u * 0.8f, paint)
        paint.clearShadowLayer()
    }

    fun releaseAll() {
        stickId = -1; fireId = -1; lookId = -1; moveX = 0f; moveZ = 0f
        Native.setMove(0f, 0f); Native.setFiring(false)
        net.input(0f, 0f, false, yaw)
    }

    fun quit() {
        releaseAll()
        net.close()
        Native.newGame()
        net.show(Mode.MENU)
    }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        if (!playing) return false
        val i = e.actionIndex
        val a = e.actionMasked
        if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_POINTER_DOWN) {
            val px = e.getX(i)
            val py = e.getY(i)
            if (px < unit * 1.4f && py < unit * 1.4f) { quit(); return true }
            if (px < width / 2) { stickId = e.getPointerId(i); stickX = px; stickY = py }
            else if (hypot(px - (width - unit * 2.6f), py - (height - unit * 2.6f)) < unit * 1.6f) {
                fireId = e.getPointerId(i)
                if (lookId < 0) { lookId = fireId; lookX = px }
            } else { lookId = e.getPointerId(i); lookX = px }
        }
        // ungli khiskao to camera ghoomta hai
        val look = e.findPointerIndex(lookId)
        if (look >= 0) {
            yaw -= (e.getX(look) - lookX) / width * 4f
            lookX = e.getX(look)
        }
        val s = e.findPointerIndex(stickId)
        if (s >= 0) {
            val x = (e.getX(s) - stickX) / unit
            val y = (e.getY(s) - stickY) / unit
            val l = maxOf(1f, hypot(x, y))
            moveX = x / l; moveZ = y / l
        }
        if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_POINTER_UP || a == MotionEvent.ACTION_CANCEL) {
            val id = e.getPointerId(i)
            val all = a != MotionEvent.ACTION_POINTER_UP
            if (all || id == stickId) { stickId = -1; moveX = 0f; moveZ = 0f }
            if (all || id == fireId) fireId = -1
            if (all || id == lookId) lookId = -1
        }
        // joystick ki disha camera ke hisaab se duniya me badlo
        val worldX = -cos(yaw) * moveX - sin(yaw) * moveZ
        val worldZ = sin(yaw) * moveX - cos(yaw) * moveZ
        Native.setAim(yaw)
        Native.setMove(worldX, worldZ)
        Native.setFiring(fireId >= 0)
        net.input(worldX, worldZ, fireId >= 0, yaw)
        return true
    }
}

class MainActivity : Activity() {
    private lateinit var surface: GLSurfaceView
    private lateinit var net: Online
    private lateinit var hud: Hud
    private lateinit var panel: LinearLayout

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN or WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        Native.loadModels(assets.open("models.bin").use { it.readBytes() })
        Native.newGame()
        Native.setAim(PI.toFloat())
        surface = GLSurfaceView(this)
        net = Online(surface) { render() }
        hud = Hud(this, net)
        surface.setEGLContextClientVersion(2)
        surface.preserveEGLContextOnPause = true
        surface.setRenderer(NativeRenderer(hud))
        panel = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER }
        setContentView(FrameLayout(this).apply {
            addView(surface)
            addView(hud)
            addView(panel, FrameLayout.LayoutParams(dp(360), FrameLayout.LayoutParams.MATCH_PARENT, Gravity.CENTER))
        })
        render()
    }

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    private fun text(value: String, size: Float, color: Int = Color.WHITE) {
        panel.addView(TextView(this).apply {
            text = value
            textSize = size
            gravity = Gravity.CENTER
            typeface = Typeface.DEFAULT_BOLD
            setTextColor(color)
            setShadowLayer(6f, 0f, 3f, Color.BLACK)
        })
    }

    private fun button(label: String, color: String, action: () -> Unit) {
        val look = GradientDrawable().apply { setColor(Color.parseColor(color)); cornerRadius = dp(14).toFloat() }
        val params = LinearLayout.LayoutParams(dp(280), dp(48)).apply { topMargin = dp(8) }
        panel.addView(Button(this).apply {
            text = label
            textSize = 16f
            setTextColor(Color.WHITE)
            background = look
            setOnClickListener { action() }
        }, params)
    }

    /** Mode ke hisaab se menu, lobby ya result dikhao. */
    private fun render() {
        panel.removeAllViews()
        panel.visibility = if (net.mode == Mode.ONLINE || net.mode == Mode.OFFLINE) View.GONE else View.VISIBLE
        when (net.mode) {
            Mode.MENU -> {
                text("MOBESTRA CHARGER", 30f, Color.parseColor("#FFB703"))
                button("QUICK MATCH", "#E63946") { net.connect("quick") }
                button("DOSTO KE SAATH (room banao)", "#1D7CF2") { net.connect("create") }
                button("ROOM CODE SE JUDO", "#2A9D8F") { askCode() }
                button("PRACTICE (offline)", "#555B6E") { Native.restart(); net.show(Mode.OFFLINE) }
            }
            Mode.CONNECTING -> {
                text(net.message, 18f)
                button("WAPAS", "#555B6E") { hud.quit() }
            }
            Mode.LOBBY -> {
                if (net.code.isNotEmpty()) {
                    text("ROOM CODE", 16f)
                    text(net.code, 44f, Color.parseColor("#FFB703"))
                }
                text(net.message, 18f)
                if (net.code.isNotEmpty()) {
                    button("DOSTO KO BULAO", "#1D7CF2") { invite() }
                    if (net.host) button("MATCH SHURU KARO", "#E63946") { net.startMatch() }
                    else text("Host ke shuru karne ka wait karo", 14f)
                }
                button("WAPAS", "#555B6E") { hud.quit() }
            }
            Mode.ENDED -> {
                text(net.message, 32f, Color.parseColor("#FFB703"))
                button("MENU", "#1D7CF2") { hud.quit() }
            }
            else -> {}
        }
    }

    private fun askCode() {
        val input = EditText(this).apply {
            hint = "5 akshar ka code"
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS
            filters = arrayOf<InputFilter>(InputFilter.LengthFilter(5))
        }
        AlertDialog.Builder(this).setTitle("Room code").setView(input)
            .setPositiveButton("JUDO") { _, _ ->
                val code = input.text.toString().trim().uppercase()
                if (code.length == 5) net.connect("code", code)
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun invite() {
        val send = Intent(Intent.ACTION_SEND).apply {
            type = "text/plain"
            putExtra(Intent.EXTRA_TEXT, "Mobestra Charger khelne aao! Game kholo, 'ROOM CODE SE JUDO' dabao aur code daalo: ${net.code}")
        }
        startActivity(Intent.createChooser(send, "Dosto ko bhejo"))
    }

    @Deprecated("Purane Android ke liye")
    override fun onBackPressed() {
        if (net.mode == Mode.MENU) finish() else hud.quit()
    }

    override fun onResume() { super.onResume(); surface.onResume() }
    override fun onPause() {
        super.onPause()
        // lobby me WhatsApp par code bhejne jaate hain, isliye sirf chalta match chhodo
        if (net.mode == Mode.ONLINE) net.leave()
        surface.onPause()
    }
}
