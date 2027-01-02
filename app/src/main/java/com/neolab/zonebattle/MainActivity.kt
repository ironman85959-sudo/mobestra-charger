package com.neolab.zonebattle

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.opengl.GLES20
import android.opengl.GLUtils
import android.graphics.Color
import android.graphics.Paint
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
    external fun loadGuns(data: ByteArray)
    external fun newGame()
    external fun surfaceCreated()
    external fun setTextures(ids: IntArray)
    external fun surfaceChanged(width: Int, height: Int)
    external fun drawFrame()
    external fun setMove(x: Float, z: Float)
    external fun setFiring(on: Boolean)
    external fun setAim(yaw: Float, pitch: Float)
    external fun jump()
    external fun setRace(on: Boolean)
    external fun reload()
    external fun reserve(): Int
    external fun reloading(): Int
    external fun restart()
    external fun state(): Int
    external fun hp(): Int
    external fun radius(): Int
    external fun botCount(): Int
    external fun joinWorld(crates: FloatArray, houses: FloatArray, props: FloatArray, areas: FloatArray, radius: Float)
    external fun setStance(stance: Int)
    external fun useMed()
    external fun pickUp()
    external fun meds(): Int
    external fun heal(): Int
    external fun myX(): Float
    external fun myZ(): Float
    external fun addSpark(x: Float, z: Float)
    external fun takeHits(): FloatArray
    external fun project(x: Float, y: Float, z: Float): FloatArray
    external fun snapshot(data: ByteArray)
    external fun netHp(): Int
    external fun netAlive(): Int
    external fun netRadius(): Int
    external fun weapon(): Int
    external fun ammo(): Int
    external fun slots(): Int
    external fun current(): Int
    external fun nearby(): Int
    external fun setScope(on: Boolean)
    external fun setSkin(skin: Int)
    external fun setQuality(level: Int)
    external fun selectSlot(slot: Int)
    external fun lock(): FloatArray
}

class Place(val name: String, val x: Float, val z: Float)

/** game.h ke areas se milta hai */
val PRACTICE_PLACES = listOf(Place("Mobestra City", 0f, 0f), Place("Nadi Park", -18f, 43f), Place("Jungle", 0f, 72f))

/** Screen par udta damage number. */
class Damage(val x: Float, val z: Float, val amount: Int, val kill: Boolean, val head: Boolean, val born: Long = System.currentTimeMillis())

/** native.cpp ke HEROES ka yahi order */
val HERO_NAMES = arrayOf("SIPAHI", "COMMANDO", "SHIKARI", "RIDER", "PILOT")

/** Render par chalne wala server (server/ folder). */
const val SERVER_URL = "wss://mobestra-charger-server.onrender.com"

val GRAPHICS = arrayOf("SMOOTH", "MEDIUM", "HIGH", "ULTRA", "MAX (bahut bhaari)")

/** purani setting: quality2 = 1 matlab ULTRA tha */
fun graphicsLevel(prefs: android.content.SharedPreferences) =
    prefs.getInt("gfx", if (prefs.getInt("quality2", 0) == 1) 3 else 0).coerceIn(0, GRAPHICS.size - 1)

enum class Mode { MENU, OFFLINE, CONNECTING, LOBBY, ONLINE, ENDED, SETTINGS, HUD_EDIT }

class NativeRenderer(private val hud: View) : GLSurfaceView.Renderer {
    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        Native.surfaceCreated()
        val files = arrayOf("tex/0.jpg", "tex/1.jpg", "tex/2.jpg", "tex/3.jpg", "tex/4.jpg", "atlas.png", "sky.jpg", "char.jpg", "fabric_n.png", "city.webp", "town.webp")
        val ids = IntArray(files.size)
        GLES20.glGenTextures(files.size, ids, 0)
        // patton ke kinare kaale na padein, isliye alpha se rang guna na ho
        val options = BitmapFactory.Options().apply { inPremultiplied = false }
        for (i in ids.indices) {
            val image = Assets.open(hud.context, files[i]).use { BitmapFactory.decodeStream(it, null, options)!! }
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, ids[i])
            GLUtils.texImage2D(GLES20.GL_TEXTURE_2D, 0, image, 0)
            GLES20.glGenerateMipmap(GLES20.GL_TEXTURE_2D)
            image.recycle()
        }
        Native.setTextures(ids)
    }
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
    var rewarded = false
    var places: List<Place> = PRACTICE_PLACES
    var mapSize = 105f
    var stance = 0
    var kills = 0
    var pitch = -0.04f
    val damages = ArrayList<Damage>()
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
                .put("f", fire).put("a", aim.toDouble()).put("s", stance).put("p", pitch.toDouble()).toString())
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

    fun select(slot: Int) { socket?.send("{\"t\":\"switch\",\"s\":$slot}") }

    var ping = -1
    fun sendPing() { socket?.send("{\"t\":\"ping\",\"at\":${System.currentTimeMillis()}}") }

    fun jump() { socket?.send("{\"t\":\"jump\"}") }

    fun reload() { socket?.send("{\"t\":\"reload\"}") }

    fun pick() { socket?.send("{\"t\":\"pick\"}") }

    fun heal() { socket?.send("{\"t\":\"heal\"}") }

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
                if (m.optInt("v") != 7) { end("Server purana hai, thodi der baad try karo"); return }
                kills = 0
                val crates = numbers(m.getJSONArray("walls"), 3)
                val houses = numbers(m.getJSONArray("houses"), 2)
                val radius = m.getDouble("map").toFloat()
                val props = numbers(m.getJSONArray("props"), 4)
                val areas = m.getJSONArray("areas")
                val list = (0 until areas.length()).map { areas.getJSONArray(it) }
                places = list.map { Place(it.getString(0), it.getDouble(1).toFloat(), it.getDouble(2).toFloat()) }
                val kinds = FloatArray(list.size * 3) { list[it / 3].getDouble(1 + (if (it % 3 == 0) 2 else it % 3 - 1)).toFloat() }
                mapSize = radius
                damages.clear()
                surface.queueEvent { Native.joinWorld(crates, houses, props, kinds, radius) }
                show(Mode.ONLINE)
                main.post(sender)
            }
            "pong" -> ping = (System.currentTimeMillis() - m.getLong("at")).toInt()
            "hit" -> {
                val x = m.getDouble("x").toFloat()
                val z = m.getDouble("z").toFloat()
                damages.add(Damage(x, z, m.getInt("d"), m.optBoolean("k"), m.optBoolean("h")))
                if (m.optBoolean("k")) kills++
                surface.queueEvent { Native.addSpark(x, z) }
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

/** Match ke dauraan: chhoona yahan, drawing HudPainter me. */
class Hud(context: Context, private val net: Online) : View(context) {
    private val sounds = Sounds(context)
    private var heardGun = -1
    private var heardClip = 0
    private var heardReload = 0
    private var heardSlots = 0
    private var heardMark = 0L
    private val painter = HudPainter()
    private val state = HudState()
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD }
    private var stickId = -1
    private var fireId = -1
    private var lookId = -1
    private var stickX = 0f
    private var stickY = 0f
    private var lookX = 0f
    private var lookY = 0f
    private var moveX = 0f
    private var moveZ = 0f
    private var yaw = PI.toFloat()

    private val unit get() = height / 10f
    private val playing get() = net.mode == Mode.ONLINE || (net.mode == Mode.OFFLINE && Native.state() == 1)

    private var scope = false
    private var lastHp = 100
    private var seenKills = 0
    private var autoRun = false
    private var pingAt = 0L
    private var bannerAt = 0L
    private var hurtAt = 0L
    private var markAt = 0L
    private var markKind = 1

    private fun setStance(value: Int) {
        net.stance = value
        Native.setStance(value)
    }

    private fun setScope(on: Boolean) { scope = on; Native.setScope(on) }

    /** udte damage number; naye hit se nishaan aur kill ginti */
    private fun effects(canvas: Canvas) {
        val now = System.currentTimeMillis()
        val fresh = Native.takeHits()
        for (i in 0 until fresh.size / 5) {
            val kill = fresh[i * 5 + 3] > 0f
            if (kill) net.kills++
            net.damages.add(Damage(fresh[i * 5], fresh[i * 5 + 1], fresh[i * 5 + 2].toInt(), kill, fresh[i * 5 + 4] > 0f))
        }
        for (d in net.damages) if (d.born > markAt) { markAt = d.born; markKind = if (d.head || d.kill) 2 else 1 }
        net.damages.removeAll { now - it.born > 900 }
        for (d in net.damages) {
            val age = (now - d.born) / 900f
            val at = Native.project(d.x, 2.2f + age * 1.2f, d.z)
            if (at[0] < 0f) continue
            text.textSize = unit * (if (d.kill || d.head) 0.65f else 0.5f)
            text.color = if (d.kill) 0xFFFF4D5A.toInt() else if (d.head) 0xFFFFB020.toInt() else Color.WHITE
            text.setShadowLayer(5f, 0f, 2f, Color.BLACK)
            val label = (if (d.head) "HEADSHOT " else "") + d.amount + (if (d.kill) "  KILL!" else "")
            canvas.drawText(label, at[0] * width, at[1] * height, text)
        }
    }

    override fun onDraw(canvas: Canvas) {
        if (net.mode != Mode.ONLINE && net.mode != Mode.OFFLINE) {
            if (scope) setScope(false)
            return
        }
        val offline = net.mode == Mode.OFFLINE
        // practice khatam: girne ki animation dikh jaaye, phir result
        if (offline && Native.state() >= 2) {
            val result = if (Native.state() == 2) "VICTORY!" else "Aap out ho gaye"
            post { if (net.mode == Mode.OFFLINE) { releaseAll(); net.show(Mode.ENDED, result) } }
            return
        }
        val now = System.currentTimeMillis()
        state.hp = (if (offline) Native.hp() else Native.netHp()).coerceIn(0, 100)
        if (state.hp < lastHp) hurtAt = now
        lastHp = state.hp
        effects(canvas)
        state.hurt = now - hurtAt < 350
        state.marker = if (now - markAt < 180) markKind else 0
        state.gun = Native.weapon().coerceIn(0, 5)
        state.clip = Native.ammo()
        state.reserve = Native.reserve()
        state.reload = Native.reloading()
        state.slots = Native.slots()
        state.cur = Native.current().coerceIn(0, 3)
        state.near = Native.nearby()
        state.meds = Native.meds()
        state.heal = Native.heal()
        state.left = if (offline) Native.botCount() else Native.netAlive()
        state.kills = net.kills
        state.run = autoRun
        state.ping = if (offline) -1 else net.ping
        if (!offline && now - pingAt > 2000) { pingAt = now; net.sendPing() }
        if (net.kills > seenKills) bannerAt = now
        seenKills = net.kills
        state.banner = if (now - bannerAt > 2500) "" else when (net.kills) { 1 -> "PEHLA KILL!"; 2 -> "DOUBLE KILL!"; 3 -> "TRIPLE KILL!"; else -> "${net.kills} KILLS!" }
        state.zone = if (offline) Native.radius() else Native.netRadius()
        state.locked = aimLock()
        state.scope = scope
        state.stance = net.stance
        state.firing = fireId >= 0
        state.yaw = yaw
        state.x = Native.myX()
        state.z = Native.myZ()
        state.outside = hypot(state.x, state.z) > state.zone
        state.mapSize = if (offline) 105f else net.mapSize
        state.places = if (offline) PRACTICE_PLACES else net.places
        state.stickX = if (stickId >= 0) stickX else -1f
        state.stickY = stickY
        state.moveX = moveX
        state.moveZ = moveZ
        hear()
        painter.draw(canvas, width.toFloat(), height.toFloat(), state)
    }

    /** goli kam hui = fire; reload shuru, nayi bandook aur nishane par goli ki bhi awaaz */
    private fun hear() {
        if (heardGun == state.gun && state.clip < heardClip) sounds.shot(state.gun)
        if (state.reload > 0 && heardReload == 0) sounds.reload()
        if (heardGun >= 0 && state.slots != heardSlots) sounds.pickup()
        if (markAt > heardMark) { heardMark = markAt; sounds.hit() }
        heardGun = state.gun; heardClip = state.clip; heardReload = state.reload; heardSlots = state.slots
    }

    fun releaseAll() {
        heardGun = -1
        autoRun = false
        stickId = -1; fireId = -1; lookId = -1; moveX = 0f; moveZ = 0f
        setScope(false)
        setStance(0)
        lastHp = 100
        Native.setMove(0f, 0f); Native.setFiring(false)
        net.input(0f, 0f, false, yaw)
    }

    fun quit() {
        releaseAll()
        net.close()
        Native.newGame()
        net.show(Mode.MENU)
    }

    private fun pressed(x: Float, y: Float): Key? = Key.values().firstOrNull { painter.hits(it, width.toFloat(), height.toFloat(), x, y) }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        if (!playing) return false
        val i = e.actionIndex
        val a = e.actionMasked
        val online = net.mode == Mode.ONLINE
        if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_POINTER_DOWN) {
            val px = e.getX(i)
            val py = e.getY(i)
            when (pressed(px, py)) {
                Key.EXIT -> { quit(); return true }
                Key.RUN -> { autoRun = !autoRun; moveX = 0f; moveZ = if (autoRun) -1f else 0f }
                Key.MED -> if (online) net.heal() else Native.useMed()
                Key.PICK -> if (online) net.pick() else Native.pickUp()
                Key.JUMP -> if (online) net.jump() else Native.jump()
                Key.RELOAD -> if (online) net.reload() else Native.reload()
                Key.SIT -> setStance(if (net.stance == 1) 0 else 1)
                Key.LIE -> setStance(if (net.stance == 2) 0 else 2)
                Key.SCOPE -> setScope(!scope)
                Key.SLOT1, Key.SLOT2, Key.SLOT3, Key.SLOT4 -> {
                    val slot = pressed(px, py)!!.ordinal - Key.SLOT1.ordinal
                    if (online) net.select(slot) else Native.selectSlot(slot)
                }
                Key.FIRE -> {
                    if (Native.weapon() == 5) sounds.swing()
                    fireId = e.getPointerId(i)
                    if (lookId < 0) { lookId = fireId; lookX = px; lookY = py }
                }
                null -> if (px < width / 2) { autoRun = false; stickId = e.getPointerId(i); stickX = px; stickY = py }
                        else { lookId = e.getPointerId(i); lookX = px; lookY = py }
            }
        }
        // ungli khiskao to camera ghoomta hai, upar-neeche bhi (scope me dheere)
        val look = e.findPointerIndex(lookId)
        if (look >= 0) {
            // zyada zoom = dheema ghoomna
            val zoom = floatArrayOf(0.8f, 0.7f, 0.55f, 0.32f, 0.18f)[state.scopeLevel]
            val feel = (if (scope) Settings.scope / 100f * zoom / 0.55f else Settings.look / 100f)
            yaw -= (e.getX(look) - lookX) / width * (if (scope) 1.4f else 4f) * feel
            net.pitch = (net.pitch - (e.getY(look) - lookY) / height * (if (scope) 0.6f else 1.6f) * feel).coerceIn(-0.6f, 0.5f)
            lookX = e.getX(look)
            lookY = e.getY(look)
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
            if (all || id == stickId) { stickId = -1; moveX = 0f; moveZ = if (autoRun) -1f else 0f }
            if (all || id == fireId) fireId = -1
            if (all || id == lookId) lookId = -1
        }
        push()
        return true
    }

    /** fire ya scope ke waqt nishana dushman ki taraf kheencho; ungli tez ghumao to chhoot jaata hai */
    private fun aimLock(): Boolean {
        if (!Settings.aimLock || (fireId < 0 && !scope)) return false
        val found = Native.lock()
        if (found[0] < 0.5f) return false
        var turn = (found[1] - yaw) % (2 * PI.toFloat())
        if (turn > PI) turn -= 2 * PI.toFloat()
        if (turn < -PI) turn += 2 * PI.toFloat()
        yaw += turn * 0.3f
        net.pitch = (net.pitch + (found[2] - net.pitch) * 0.3f).coerceIn(-0.6f, 0.5f)
        push()
        return true
    }

    private fun push() {
        // joystick ki disha camera ke hisaab se duniya me badlo; scope me chaal dheemi
        val speed = if (scope) 0.45f else 1f
        val worldX = (-cos(yaw) * moveX - sin(yaw) * moveZ) * speed
        val worldZ = (sin(yaw) * moveX - cos(yaw) * moveZ) * speed
        Native.setAim(yaw, net.pitch)
        Native.setMove(worldX, worldZ)
        Native.setFiring(fireId >= 0)
        net.input(worldX, worldZ, fireId >= 0, yaw)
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
        val wanted = Assets.missing(this)
        if (wanted.isEmpty()) startGame() else fetch(wanted)
    }

    /** pehli baar: game ki bhaari files server se */
    private fun fetch(wanted: List<Assets.Item>) {
        val size = wanted.sumOf { it.size } / 1_000_000
        val status = label("GAME DATA DOWNLOAD HO RAHA HAI (${size} MB)", 16f)
        val bar = android.widget.ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal)
        val retry = android.widget.Button(this).apply { text = "DOBARA KOSHISH"; visibility = View.GONE; setOnClickListener { fetch(wanted) } }
        setContentView(android.widget.LinearLayout(this).apply {
            orientation = android.widget.LinearLayout.VERTICAL
            setGravity(Gravity.CENTER)
            setBackgroundColor(Color.rgb(11, 15, 24))
            setPadding(dp(60), dp(20), dp(60), dp(20))
            addView(status)
            addView(bar, android.widget.LinearLayout.LayoutParams(android.widget.LinearLayout.LayoutParams.MATCH_PARENT, dp(30)))
            addView(retry)
        })
        Thread {
            try {
                Assets.download(this, Assets.missing(this)) { percent -> runOnUiThread { bar.progress = percent; status.text = "GAME DATA: $percent%  (${size} MB, sirf ek baar)" } }
                runOnUiThread { if (!isDestroyed) startGame() }
            } catch (e: Exception) {
                runOnUiThread { status.text = "Download ruk gaya. Internet dekho. (${e.message})"; retry.visibility = View.VISIBLE }
            }
        }.start()
    }

    private fun startGame() {
        Native.loadModels(Assets.open(this, "models.bin").use { it.readBytes() })
        Native.loadGuns(assets.open("guns.bin").use { it.readBytes() })
        Native.newGame()
        Native.setAim(PI.toFloat(), -0.04f)
        Settings.load(this)
        surface = GLSurfaceView(this)
        net = Online(surface) { render() }
        hud = Hud(this, net)
        net.skin = getPreferences(Context.MODE_PRIVATE).getInt("skin", 0).coerceIn(0, HERO_NAMES.size - 1)
        Native.setSkin(net.skin)
        Native.setQuality(graphicsLevel(getPreferences(Context.MODE_PRIVATE)))
        surface.setEGLContextClientVersion(3)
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
    ).apply { setCornerRadius(dp(minOf(radius, 6)).toFloat()); setStroke(dp(1), 0x8827E0C4.toInt()) }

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
        textSize = 14f
        letterSpacing = 0.12f
        setShadowLayer(4f, 0f, 2f, Color.BLACK)
        setOnTouchListener { v, e ->
            val s = if (e.action == MotionEvent.ACTION_DOWN) 0.94f else if (e.action == MotionEvent.ACTION_UP || e.action == MotionEvent.ACTION_CANCEL) 1f else v.scaleX
            v.animate().scaleX(s).scaleY(s).setDuration(80).start()
            false
        }
        typeface = Typeface.DEFAULT_BOLD
        setTextColor(Color.WHITE)
        background = box(Color.parseColor(from), Color.parseColor(to), 12)
        stateListAnimator = null
        setOnClickListener { action() }
    }

    private fun LinearLayout.row(view: View, width: Int = 250, height: Int = 46) {
        addView(view, LinearLayout.LayoutParams(dp(width), if (height > 0) dp(height) else -2).apply { topMargin = dp(8) })
    }

    private fun slider(card: LinearLayout, name: String, low: Int, high: Int, now: Int, change: (Int) -> Unit) {
        val title = label("$name: $now%", 13f)
        card.row(title, 300, 0)
        card.row(android.widget.SeekBar(this).apply {
            max = high - low
            progress = now - low
            setOnSeekBarChangeListener(object : android.widget.SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(bar: android.widget.SeekBar, value: Int, fromUser: Boolean) {
                    title.text = "$name: ${value + low}%"
                    change(value + low)
                }
                override fun onStartTrackingTouch(bar: android.widget.SeekBar) {}
                override fun onStopTrackingTouch(bar: android.widget.SeekBar) {}
            })
        }, 300, 30)
    }

    private fun column() = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        setGravity(Gravity.CENTER)
        setPadding(dp(16), dp(10), dp(16), dp(12))
        background = box(0xEB0B1220.toInt(), 0xB3132036.toInt(), 6)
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
                card.row(android.widget.ImageView(this).apply { setImageResource(R.drawable.logo) }, 250, 44)
                card.row(label("MOBESTRA CHARGER", 22f, Color.parseColor("#FFB020")), 250, 0)
                card.row(button("▶  QUICK MATCH", "#E89A10", "#A85F00") { net.connect("quick") })
                card.row(button("DOSTO KA ROOM BANAO", "#0F7F72", "#0A4A52") { net.connect("create") })
                card.row(button("ROOM CODE SE JUDO", "#1C3358", "#122039") { askCode() })
                card.row(button("PRACTICE (offline)", "#222C40", "#141B2A") { net.damages.clear(); net.kills = 0; Native.setRace(false); Native.restart(); net.show(Mode.OFFLINE) })
                card.row(button("CAR RACE (3 LAP)", "#E89A10", "#A85F00") { net.damages.clear(); net.kills = 0; Native.setRace(true); Native.restart(); net.show(Mode.OFFLINE) }, 250, 38)
                val prefs = getPreferences(Context.MODE_PRIVATE)
                val level = graphicsLevel(prefs)
                card.row(button("GRAPHICS: " + GRAPHICS[level], "#222C40", "#141B2A") {
                    val next = (level + 1) % GRAPHICS.size
                    prefs.edit().putInt("gfx", next).apply()
                    Native.setQuality(next)
                    render()
                }, 250, 38)
                net.rewarded = false
                val wallet = getPreferences(Context.MODE_PRIVATE)
                val today = System.currentTimeMillis() / 86_400_000L
                if (wallet.getLong("day", 0L) != today)
                    wallet.edit().putLong("day", today).putInt("coins", wallet.getInt("coins", 0) + 50).apply()
                card.row(label("Coins ${wallet.getInt("coins", 0)}  (roz +50)", 14f), 250, 0)
                card.row(button("SUPPORT KARO (UPI)", "#3D4F5C", "#26333D") {
                    val uri = android.net.Uri.parse("upi://pay?pa=8595945771.wallet@phonepe&pn=Mobestra%20Charger&cu=INR&tn=Game%20support")
                    try { startActivity(android.content.Intent(android.content.Intent.ACTION_VIEW, uri)) }
                    catch (e: android.content.ActivityNotFoundException) { android.widget.Toast.makeText(this, "UPI app nahi mila", android.widget.Toast.LENGTH_SHORT).show() }
                }, 250, 38)
                card.row(button("SETTINGS (HUD, sensitivity)", "#222C40", "#141B2A") { net.show(Mode.SETTINGS) }, 250, 38)
                // chhoti screen par menu scroll ho jaaye
                place(android.widget.ScrollView(this).apply { addView(card) }, Gravity.CENTER_VERTICAL or Gravity.START)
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
                card.row(button("WAPAS", "#222C40", "#141B2A") { hud.quit() })
            }
            Mode.LOBBY -> {
                if (net.code.isNotEmpty()) {
                    card.row(label("ROOM CODE", 13f), 250, 0)
                    card.row(label(net.code, 38f, Color.parseColor("#FFB020")), 250, 0)
                }
                card.row(label(net.message, 16f), 280, 0)
                if (net.code.isNotEmpty()) {
                    card.row(button("DOSTO KO BULAO", "#0F7F72", "#0A4A52") { invite() })
                    if (net.host) card.row(button("▶  MATCH SHURU KARO", "#E89A10", "#A85F00") { net.startMatch() })
                    else card.row(label("Host ke shuru karne ka wait karo", 13f), 250, 0)
                }
                card.row(button("WAPAS", "#222C40", "#141B2A") { hud.quit() })
            }
            Mode.ENDED -> {
                val prefs = getPreferences(Context.MODE_PRIVATE)
                val earned = net.kills * 10 + if (net.message == "VICTORY!") 100 else 20
                if (!net.rewarded) {
                    net.rewarded = true
                    prefs.edit().putInt("coins", prefs.getInt("coins", 0) + earned)
                        .putInt("matches", prefs.getInt("matches", 0) + 1)
                        .putInt("wins", prefs.getInt("wins", 0) + if (net.message == "VICTORY!") 1 else 0)
                        .putInt("total", prefs.getInt("total", 0) + net.kills).apply()
                }
                card.row(label("Kills ${net.kills}   Coins +$earned", 18f), 300, 0)
                card.row(label(net.message, 30f, Color.parseColor("#FFB020")), 300, 0)
                card.row(button("MENU", "#0F7F72", "#0A4A52") { hud.quit() })
            }
            Mode.SETTINGS -> {
                val stats = getPreferences(Context.MODE_PRIVATE)
                card.row(label("Matches ${stats.getInt("matches", 0)}  Jeet ${stats.getInt("wins", 0)}  Kills ${stats.getInt("total", 0)}", 14f), 280, 0)
                card.row(label("SETTINGS", 20f, Color.parseColor("#FFB020")), 300, 0)
                slider(card, "Camera sensitivity", 30, 250, Settings.look) { Settings.look = it }
                slider(card, "Scope sensitivity", 30, 250, Settings.scope) { Settings.scope = it }
                slider(card, "Button ka naap", 70, 140, Settings.size) { Settings.size = it; HudLayout.scale = it / 100f }
                slider(card, "Awaaz", 0, 100, Settings.volume) { Settings.volume = it }
                card.row(button(if (Settings.aimLock) "AIM LOCK: ON" else "AIM LOCK: OFF", "#8A1F33", "#541020") {
                    Settings.aimLock = !Settings.aimLock; net.show(Mode.SETTINGS)
                }, 300, 40)
                card.row(button("HUD ADJUST KARO", "#0F7F72", "#0A4A52") { net.show(Mode.HUD_EDIT) }, 300, 40)
                card.row(button("SAVE", "#E89A10", "#A85F00") { Settings.save(this); net.show(Mode.MENU) }, 300, 40)
                place(android.widget.ScrollView(this).apply { addView(card) }, Gravity.CENTER)
                return
            }
            Mode.HUD_EDIT -> {
                val editor = HudEditor(this)
                panel.addView(editor, FrameLayout.LayoutParams(-1, -1))
                val bar = LinearLayout(this)
                bar.addView(button("SAVE", "#E89A10", "#A85F00") { Settings.save(this); net.show(Mode.SETTINGS) }, dp(110), dp(42))
                bar.addView(button("RESET", "#222C40", "#141B2A") { HudLayout.dx.fill(0f); HudLayout.dy.fill(0f); editor.invalidate() }, dp(110), dp(42))
                place(bar, Gravity.CENTER)
                return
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
        if (!::hud.isInitialized || net.mode == Mode.MENU) finish() else hud.quit()
    }

    override fun onResume() { super.onResume(); if (::surface.isInitialized) surface.onResume() }
    override fun onPause() {
        super.onPause()
        // lobby me WhatsApp par code bhejne jaate hain, isliye sirf chalta match chhodo
        if (!::surface.isInitialized) return
        if (net.mode == Mode.ONLINE) net.leave()
        surface.onPause()
    }
}
