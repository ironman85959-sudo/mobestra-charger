package com.neolab.zonebattle

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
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
    external fun owned(): Int
    external fun setScope(on: Boolean)
    external fun setSkin(skin: Int)
    external fun switchGun()
}

/** native.cpp ke HEROES ka yahi order */
val HERO_NAMES = arrayOf("HUNTER", "KNIGHT", "BARBARIAN", "MAGE", "SCOUT")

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
    var skin = 0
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
                webSocket.send(JSONObject().put("t", "join").put("mode", how).put("code", room).put("skin", skin).toString())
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

    fun switchGun() { socket?.send("{\"t\":\"switch\"}") }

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
val GUNS = arrayOf("PISTOL", "RIFLE", "SHOTGUN")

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
    private val mask = Path()

    private val unit get() = height / 10f
    private val playing get() = net.mode == Mode.ONLINE || (net.mode == Mode.OFFLINE && Native.state() == 1)

    private var scope = false

    // gol buttons ki jagah (x, y, radius)
    private fun fireSpot() = floatArrayOf(width - unit * 2.3f, height - unit * 2.5f, unit * 1.15f)
    private fun scopeSpot() = floatArrayOf(width - unit * 1.2f, height - unit * 5.0f, unit * 0.75f)
    private fun gunSpot() = floatArrayOf(width - unit * 4.6f, height - unit * 1.4f, unit * 0.8f)
    private fun hit(spot: FloatArray, x: Float, y: Float) = hypot(x - spot[0], y - spot[1]) < spot[2] * 1.3f

    private fun setScope(on: Boolean) { scope = on; Native.setScope(on) }

    private fun round(canvas: Canvas, spot: FloatArray, fill: Int, label: String) {
        paint.style = Paint.Style.FILL
        paint.color = fill
        canvas.drawCircle(spot[0], spot[1], spot[2], paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = unit * 0.07f
        paint.color = 0xCCFFFFFF.toInt()
        canvas.drawCircle(spot[0], spot[1], spot[2], paint)
        paint.style = Paint.Style.FILL
        paint.color = Color.WHITE
        paint.textSize = spot[2] * 0.42f
        canvas.drawText(label, spot[0], spot[1] + paint.textSize * 0.35f, paint)
    }

    private fun chip(canvas: Canvas, cx: Float, cy: Float, half: Float, label: String) {
        paint.style = Paint.Style.FILL
        paint.color = 0x99101828.toInt()
        bar.set(cx - half, cy - unit * 0.4f, cx + half, cy + unit * 0.4f)
        canvas.drawRoundRect(bar, unit * 0.4f, unit * 0.4f, paint)
        paint.color = Color.WHITE
        paint.textSize = unit * 0.42f
        canvas.drawText(label, cx, cy + unit * 0.15f, paint)
    }

    override fun onDraw(canvas: Canvas) {
        if (net.mode != Mode.ONLINE && net.mode != Mode.OFFLINE) {
            if (scope) setScope(false)
            return
        }
        val offline = net.mode == Mode.OFFLINE
        // practice khatam: main screen par result dikhao
        if (offline && Native.state() >= 2) {
            val text = if (Native.state() == 2) "VICTORY!" else "Aap out ho gaye"
            post { if (net.mode == Mode.OFFLINE) { releaseAll(); net.show(Mode.ENDED, text) } }
            return
        }
        val u = unit
        val midX = width / 2f
        val midY = height / 2f

        if (scope) {  // scope: gol sheesha, bahar kaala
            val r = height * 0.46f
            mask.reset()
            mask.fillType = Path.FillType.EVEN_ODD
            mask.addRect(0f, 0f, width.toFloat(), height.toFloat(), Path.Direction.CW)
            mask.addCircle(midX, midY, r, Path.Direction.CW)
            paint.style = Paint.Style.FILL
            paint.color = 0xF2000000.toInt()
            canvas.drawPath(mask, paint)
            paint.color = Color.BLACK
            paint.strokeWidth = u * 0.03f
            canvas.drawLine(midX - r, midY, midX + r, midY, paint)
            canvas.drawLine(midX, midY - r, midX, midY + r, paint)
            paint.color = 0xFFE3342F.toInt()
            canvas.drawCircle(midX, midY, u * 0.08f, paint)
        } else {  // crosshair
            paint.color = Color.WHITE
            paint.strokeWidth = u * 0.06f
            for ((dx, dy) in listOf(1f to 0f, -1f to 0f, 0f to 1f, 0f to -1f))
                canvas.drawLine(midX + dx * u * 0.15f, midY + dy * u * 0.15f, midX + dx * u * 0.4f, midY + dy * u * 0.4f, paint)
        }

        // joystick
        paint.style = Paint.Style.FILL
        paint.color = 0x44FFFFFF
        val cx = if (stickId >= 0) stickX else u * 2.4f
        val cy = if (stickId >= 0) stickY else height - u * 2.6f
        canvas.drawCircle(cx, cy, u * 1.5f, paint)
        paint.color = 0xAAFFFFFF.toInt()
        canvas.drawCircle(cx + moveX * u, cy + moveZ * u, u * 0.6f, paint)

        val gun = Native.weapon().coerceIn(0, 2)
        val more = Native.owned() and (1 shl gun).inv() != 0
        round(canvas, fireSpot(), if (fireId >= 0) 0xEEE63946.toInt() else 0xAAE63946.toInt(), "FIRE")
        round(canvas, scopeSpot(), if (scope) 0xEEFFB703.toInt() else 0x99101828.toInt(), "SCOPE")
        round(canvas, gunSpot(), if (more) 0xCC1D7CF2.toInt() else 0x66101828, "BADLO")

        // HP aur bandook
        val hp = (if (offline) Native.hp() else Native.netHp()).coerceIn(0, 100)
        paint.style = Paint.Style.FILL
        paint.color = 0xAA101828.toInt()
        bar.set(midX - u * 2.6f, height - u * 0.75f, midX + u * 2.6f, height - u * 0.3f)
        canvas.drawRoundRect(bar, u * 0.22f, u * 0.22f, paint)
        paint.color = if (hp > 35) 0xFF38C172.toInt() else 0xFFE3342F.toInt()
        bar.right = bar.left + u * 5.2f * hp / 100f
        canvas.drawRoundRect(bar, u * 0.22f, u * 0.22f, paint)
        paint.color = Color.WHITE
        paint.textSize = u * 0.36f
        canvas.drawText("HP $hp", midX, height - u * 0.4f, paint)
        chip(canvas, midX, height - u * 1.35f, u * 2f, "${GUNS[gun]}  •  ${Native.ammo()}")

        // upar: zinda, zone, bahar
        val zone = if (offline) Native.radius() else Native.netRadius()
        val left = if (offline) "DUSHMAN ${Native.botCount()}" else "ZINDA ${Native.netAlive()}"
        chip(canvas, midX - u * 1.9f, u * 0.7f, u * 1.7f, left)
        chip(canvas, midX + u * 1.9f, u * 0.7f, u * 1.7f, "ZONE ${zone}m")
        chip(canvas, u * 0.9f, u * 0.7f, u * 0.6f, "✕")
    }

    fun releaseAll() {
        stickId = -1; fireId = -1; lookId = -1; moveX = 0f; moveZ = 0f
        setScope(false)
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
            when {
                px < unit * 1.6f && py < unit * 1.4f -> { quit(); return true }
                hit(scopeSpot(), px, py) -> setScope(!scope)
                hit(gunSpot(), px, py) -> if (net.mode == Mode.ONLINE) net.switchGun() else Native.switchGun()
                px < width / 2 -> { stickId = e.getPointerId(i); stickX = px; stickY = py }
                hit(fireSpot(), px, py) -> {
                    fireId = e.getPointerId(i)
                    if (lookId < 0) { lookId = fireId; lookX = px }
                }
                else -> { lookId = e.getPointerId(i); lookX = px }
            }
        }
        // ungli khiskao to camera ghoomta hai (scope me dheere)
        val look = e.findPointerIndex(lookId)
        if (look >= 0) {
            yaw -= (e.getX(look) - lookX) / width * (if (scope) 1.4f else 4f)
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
        // joystick ki disha camera ke hisaab se duniya me badlo; scope me chaal dheemi
        val speed = if (scope) 0.45f else 1f
        val worldX = (-cos(yaw) * moveX - sin(yaw) * moveZ) * speed
        val worldZ = (sin(yaw) * moveX - cos(yaw) * moveZ) * speed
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
    private lateinit var panel: FrameLayout

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN or WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        Native.loadModels(assets.open("models.bin").use { it.readBytes() })
        Native.newGame()
        Native.setAim(PI.toFloat())
        surface = GLSurfaceView(this)
        net = Online(surface) { render() }
        hud = Hud(this, net)
        net.skin = getPreferences(Context.MODE_PRIVATE).getInt("skin", 0).coerceIn(0, HERO_NAMES.size - 1)
        Native.setSkin(net.skin)
        surface.setEGLContextClientVersion(2)
        surface.preserveEGLContextOnPause = true
        surface.setRenderer(NativeRenderer(hud))
        panel = FrameLayout(this)
        setContentView(FrameLayout(this).apply {
            addView(surface)
            addView(hud)
            addView(panel)
        })
        render()
    }

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    private fun box(color: Int, color2: Int, radius: Int) = GradientDrawable(
        GradientDrawable.Orientation.LEFT_RIGHT, intArrayOf(color, color2)
    ).apply { setCornerRadius(dp(radius).toFloat()) }

    private fun label(value: String, size: Float, color: Int = Color.WHITE) = TextView(this).apply {
        text = value
        textSize = size
        setGravity(Gravity.CENTER)
        typeface = Typeface.DEFAULT_BOLD
        setTextColor(color)
        setShadowLayer(6f, 0f, 3f, Color.BLACK)
    }

    private fun button(value: String, from: String, to: String, action: () -> Unit) = Button(this).apply {
        text = value
        textSize = 15f
        typeface = Typeface.DEFAULT_BOLD
        setTextColor(Color.WHITE)
        background = box(Color.parseColor(from), Color.parseColor(to), 12)
        stateListAnimator = null
        setOnClickListener { action() }
    }

    private fun LinearLayout.row(view: View, width: Int = 250, height: Int = 46) {
        addView(view, LinearLayout.LayoutParams(dp(width), if (height > 0) dp(height) else -2).apply { topMargin = dp(8) })
    }

    private fun column() = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        setGravity(Gravity.CENTER)
        setPadding(dp(16), dp(10), dp(16), dp(12))
        background = box(0xE6101828.toInt(), 0xCC1B2440.toInt(), 18)
    }

    private fun pick(step: Int) {
        net.skin = (net.skin + step + HERO_NAMES.size) % HERO_NAMES.size
        Native.setSkin(net.skin)
        getPreferences(Context.MODE_PRIVATE).edit().putInt("skin", net.skin).apply()
        render()
    }

    private fun place(view: View, gravity: Int) {
        panel.addView(view, FrameLayout.LayoutParams(-2, -2, gravity).apply { setMargins(dp(20), dp(8), dp(20), dp(12)) })
    }

    /** Mode ke hisaab se menu, lobby ya result dikhao. */
    private fun render() {
        panel.removeAllViews()
        panel.visibility = if (net.mode == Mode.ONLINE || net.mode == Mode.OFFLINE) View.GONE else View.VISIBLE
        val card = column()
        when (net.mode) {
            Mode.MENU -> {
                card.row(label("MOBESTRA CHARGER", 22f, Color.parseColor("#FFB703")), 250, 0)
                card.row(button("▶  QUICK MATCH", "#E63946", "#FF7B39") { net.connect("quick") })
                card.row(button("DOSTO KA ROOM BANAO", "#1D7CF2", "#36B3F5") { net.connect("create") })
                card.row(button("ROOM CODE SE JUDO", "#168F80", "#34C3A6") { askCode() })
                card.row(button("PRACTICE (offline)", "#4A5068", "#6B7390") { Native.restart(); net.show(Mode.OFFLINE) })
                place(card, Gravity.CENTER_VERTICAL or Gravity.START)
                // neeche daayein: character chuno
                val chooser = LinearLayout(this).apply { setGravity(Gravity.CENTER) }
                chooser.addView(button("◀", "#1B2440", "#33416B") { pick(-1) }, dp(52), dp(46))
                chooser.addView(label(HERO_NAMES[net.skin], 18f), dp(150), dp(46))
                chooser.addView(button("▶", "#33416B", "#1B2440") { pick(1) }, dp(52), dp(46))
                place(chooser, Gravity.BOTTOM or Gravity.END)
                return
            }
            Mode.CONNECTING -> {
                card.row(label(net.message, 16f), 320, 0)
                card.row(button("WAPAS", "#4A5068", "#6B7390") { hud.quit() })
            }
            Mode.LOBBY -> {
                if (net.code.isNotEmpty()) {
                    card.row(label("ROOM CODE", 13f), 250, 0)
                    card.row(label(net.code, 38f, Color.parseColor("#FFB703")), 250, 0)
                }
                card.row(label(net.message, 16f), 280, 0)
                if (net.code.isNotEmpty()) {
                    card.row(button("DOSTO KO BULAO", "#1D7CF2", "#36B3F5") { invite() })
                    if (net.host) card.row(button("▶  MATCH SHURU KARO", "#E63946", "#FF7B39") { net.startMatch() })
                    else card.row(label("Host ke shuru karne ka wait karo", 13f), 250, 0)
                }
                card.row(button("WAPAS", "#4A5068", "#6B7390") { hud.quit() })
            }
            Mode.ENDED -> {
                card.row(label(net.message, 30f, Color.parseColor("#FFB703")), 300, 0)
                card.row(button("MENU", "#1D7CF2", "#36B3F5") { hud.quit() })
            }
            else -> return
        }
        place(card, Gravity.CENTER)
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
