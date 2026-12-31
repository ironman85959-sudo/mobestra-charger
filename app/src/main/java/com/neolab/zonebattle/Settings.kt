package com.neolab.zonebattle

import android.content.Context
import android.graphics.Canvas
import android.media.AudioAttributes
import android.media.SoundPool
import android.view.MotionEvent
import android.view.View
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.sin
import kotlin.random.Random

/** Player ki settings: sensitivity, awaaz aur HUD ki jagah. Phone me save hoti hain. */
object Settings {
    var look = 100      // percent
    var scope = 100
    var size = 100      // button ka naap
    var volume = 80
    var aimLock = true

    fun load(context: Context) {
        val p = context.getSharedPreferences("settings", Context.MODE_PRIVATE)
        look = p.getInt("look", 100); scope = p.getInt("scope", 100)
        size = p.getInt("size", 100); volume = p.getInt("volume", 80); aimLock = p.getBoolean("aimLock", true)
        HudLayout.scale = size / 100f
        for (key in Key.values()) {
            HudLayout.dx[key.ordinal] = p.getFloat("x_${key.name}", 0f)
            HudLayout.dy[key.ordinal] = p.getFloat("y_${key.name}", 0f)
        }
    }

    fun save(context: Context) {
        val e = context.getSharedPreferences("settings", Context.MODE_PRIVATE).edit()
        e.putBoolean("aimLock", aimLock)
        e.putInt("look", look).putInt("scope", scope).putInt("size", size).putInt("volume", volume)
        for (key in Key.values()) {
            e.putFloat("x_${key.name}", HudLayout.dx[key.ordinal])
            e.putFloat("y_${key.name}", HudLayout.dy[key.ordinal])
        }
        e.apply()
    }
}

/** Buttons ko ungli se khiskane wali screen. */
class HudEditor(context: Context) : View(context) {
    private val painter = HudPainter()
    private val sample = HudState().apply { slots = 0x06010532 or 0; cur = 0; gun = 1; clip = 30; reserve = 90; left = 9 }
    private var dragging: Key? = null
    private var lastX = 0f
    private var lastY = 0f

    override fun onDraw(canvas: Canvas) = painter.draw(canvas, width.toFloat(), height.toFloat(), sample)

    override fun onTouchEvent(e: MotionEvent): Boolean {
        val w = width.toFloat()
        val h = height.toFloat()
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> dragging = Key.values().firstOrNull { it != Key.EXIT && painter.hits(it, w, h, e.x, e.y) }
            MotionEvent.ACTION_MOVE -> dragging?.let {
                // screen ke bahar na jaaye
                val s = painter.spot(it, w, h)
                val n = h / 10f
                HudLayout.dx[it.ordinal] += ((s[0] + e.x - lastX).coerceIn(s[2], w - s[2]) - s[0]) / n
                HudLayout.dy[it.ordinal] += ((s[1] + e.y - lastY).coerceIn(s[2], h - s[2]) - s[1]) / n
                invalidate()
            }
            else -> dragging = null
        }
        lastX = e.x
        lastY = e.y
        return true
    }
}

/** Har bandook ki apni awaaz, code se banayi hui (koi file download nahi). */
class Sounds(context: Context) {
    private val pool = SoundPool.Builder().setMaxStreams(6).setAudioAttributes(
        AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build()
    ).build()
    private val rate = 22050
    private val random = Random(7)

    // pistol: tez patakha; rifle: chhota bhaari; shotgun: lamba dhamaka
    private val shots = intArrayOf(
        make(context, "pistol", 0.22f) { t -> noise(0.55f) * exp(-t * 28) + tone(t, 190f) * exp(-t * 22) * 0.6f },
        make(context, "rifle", 0.16f) { t -> noise(0.35f) * exp(-t * 34) + tone(t, 105f) * exp(-t * 26) * 0.9f },
        make(context, "shotgun", 0.5f) { t -> noise(0.18f) * exp(-t * 9) * 1.4f + tone(t, 62f) * exp(-t * 11) },
        make(context, "smg", 0.1f) { t -> noise(0.5f) * exp(-t * 55) + tone(t, 150f) * exp(-t * 45) * 0.6f },
        make(context, "sniper", 0.8f) { t -> noise(0.25f) * exp(-t * 6) * 1.5f + tone(t, 75f) * exp(-t * 7) },
    )
    private val swing = make(context, "swing", 0.2f) { t -> noise(0.9f) * sin(PI.toFloat() * t / 0.2f) * 0.35f }
    private val reload = make(context, "reload", 0.45f) { t -> click(t, 0.02f) + click(t, 0.3f) }
    private val hit = make(context, "hit", 0.09f) { t -> tone(t, 1500f) * exp(-t * 45) * 0.6f }
    private val pickup = make(context, "pickup", 0.2f) { t -> tone(t, if (t < 0.09f) 660f else 990f) * 0.4f * exp(-t * 9) }
    private var smooth = 0f

    private fun noise(sharp: Float): Float {
        smooth += (random.nextFloat() * 2 - 1 - smooth) * sharp
        return smooth
    }

    private fun tone(t: Float, f: Float) = sin(2 * PI.toFloat() * f * t)
    private fun click(t: Float, at: Float) = if (t < at) 0f else noise(0.8f) * exp(-(t - at) * 60) * 0.7f

    private fun make(context: Context, name: String, seconds: Float, wave: (Float) -> Float): Int {
        val count = (rate * seconds).toInt()
        val b = ByteBuffer.allocate(44 + count * 2).order(ByteOrder.LITTLE_ENDIAN)
        b.put("RIFF".toByteArray()).putInt(36 + count * 2).put("WAVEfmt ".toByteArray())
        b.putInt(16).putShort(1).putShort(1).putInt(rate).putInt(rate * 2).putShort(2).putShort(16)
        b.put("data".toByteArray()).putInt(count * 2)
        for (i in 0 until count) b.putShort((wave(i.toFloat() / rate).coerceIn(-1f, 1f) * 30000).toInt().toShort())
        val file = File(context.cacheDir, "$name.wav")
        file.writeBytes(b.array())
        return pool.load(file.path, 1)
    }

    private fun play(id: Int) {
        val v = Settings.volume / 100f
        if (v > 0f) pool.play(id, v, v, 1, 0, 1f)
    }

    fun shot(gun: Int) = play(shots[gun.coerceIn(0, 4)])
    fun swing() = play(swing)
    fun reload() = play(reload)
    fun hit() = play(hit)
    fun pickup() = play(pickup)
}
