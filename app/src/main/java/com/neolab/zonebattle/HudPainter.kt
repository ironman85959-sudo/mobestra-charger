package com.neolab.zonebattle

import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Typeface
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.roundToInt
import kotlin.math.sin

/** HUD jo kuch dikhata hai. Painter sirf isse padhta hai. */
class HudState {
    var hp = 100; var gun = 0; var clip = 12; var reserve = 36; var reload = 0
    var locked = false
    var slots = (1 shl 16) or (6 shl 24); var cur = 2; var near = -1
    var banner = ""; var ping = -1; var run = false; var meds = 1; var heal = 0; var left = 0; var kills = 0; var zone = 85
    var scope = false; var stance = 0; var firing = false; var outside = false; var hurt = false
    var marker = 0  // 0 kuch nahi, 1 lagi, 2 headshot ya kill
    var yaw = 0f; var x = 0f; var z = 0f; var mapSize = 90f
    var places: List<Place> = emptyList()
    fun slotGun(i: Int) = ((slots shr (8 * i)) and 15) - 1
    fun slotScope(i: Int) = (slots shr (8 * i + 4)) and 15
    val scopeLevel get() = slotScope(cur).coerceIn(0, 4)
    var stickX = -1f; var stickY = -1f; var moveX = 0f; var moveZ = 0f
}

enum class Key { FIRE, SCOPE, JUMP, SIT, LIE, RELOAD, PICK, MED, SLOT1, SLOT2, SLOT3, SLOT4, EXIT, RUN }

/** Player ne button kahan rakhe hain (n = screen ki oonchai ka dasvan hissa). */
object HudLayout {
    val dx = FloatArray(Key.values().size)
    val dy = FloatArray(Key.values().size)
    var scale = 1f
}

/** bandookon ke naam, apne: pistol, rifle, shotgun, SMG, sniper, chaaku */
val GUN_NAMES = arrayOf("TARA-9", "BIJLI AR", "GARAJ 12", "PHURTI SMG", "NISHANA SR", "KATAR")
val SCOPE_NAMES = arrayOf("", "RED DOT", "2x", "4x", "8x")

/** "Charger" roop: gehra neela panel, bijli jaisa amber aur teal, kate hue kone. */
class HudPainter {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD }
    private val path = Path()
    private val box = RectF()
    private val amber = 0xFFFFB020.toInt()
    private val teal = 0xFF27E0C4.toInt()
    private val red = 0xFFFF4D5A.toInt()
    private val white = 0xFFF4F8FF.toInt()
    private val panel = 0xB80B1220.toInt()
    private var u = 100f

    /** button ki jagah: x, y, aadha naap */
    fun spot(key: Key, w: Float, h: Float): FloatArray {
        val n = h / 10f
        val s = when (key) {
            Key.FIRE -> floatArrayOf(w - n * 2.3f, h - n * 2.6f, n * 1.1f)
            Key.SCOPE -> floatArrayOf(w - n * 1.0f, h - n * 4.6f, n * 0.62f)
            Key.JUMP -> floatArrayOf(w - n * 0.8f, h - n * 1.4f, n * 0.62f)
            Key.SIT -> floatArrayOf(w - n * 4.4f, h - n * 1.1f, n * 0.6f)
            Key.LIE -> floatArrayOf(w - n * 5.9f, h - n * 1.1f, n * 0.6f)
            Key.RELOAD -> floatArrayOf(w - n * 4.5f, h - n * 2.8f, n * 0.62f)
            Key.PICK -> floatArrayOf(w - n * 3.9f, h - n * 4.4f, n * 0.62f)
            Key.MED -> floatArrayOf(w / 2 - n * 3.8f, h - n * 1.0f, n * 0.65f)
            Key.SLOT1 -> floatArrayOf(w / 2 - n * 2.25f, h - n * 1.3f, n * 0.62f)
            Key.SLOT2 -> floatArrayOf(w / 2 - n * 0.75f, h - n * 1.3f, n * 0.62f)
            Key.SLOT3 -> floatArrayOf(w / 2 + n * 0.75f, h - n * 1.3f, n * 0.62f)
            Key.SLOT4 -> floatArrayOf(w / 2 + n * 2.25f, h - n * 1.3f, n * 0.62f)
            Key.EXIT -> floatArrayOf(w - n * 0.7f, n * 0.7f, n * 0.45f)
            Key.RUN -> floatArrayOf(n * 2.4f, h - n * 5.4f, n * 0.55f)
        }
        if (key != Key.EXIT) {
            s[0] += HudLayout.dx[key.ordinal] * n
            s[1] += HudLayout.dy[key.ordinal] * n
            if (key < Key.SLOT1) s[2] *= HudLayout.scale
        }
        return s
    }

    fun hits(key: Key, w: Float, h: Float, x: Float, y: Float): Boolean {
        val s = spot(key, w, h)
        return if (key >= Key.SLOT1 && key <= Key.SLOT4) kotlin.math.abs(x - s[0]) < h / 10f * 0.72f && kotlin.math.abs(y - s[1]) < s[2]
        else hypot(x - s[0], y - s[1]) < s[2] * 1.15f
    }

    private fun fill(color: Int) { paint.style = Paint.Style.FILL; paint.color = color }
    private fun line(color: Int, width: Float) { paint.style = Paint.Style.STROKE; paint.strokeWidth = u * width; paint.color = color }

    private fun text(c: Canvas, value: String, x: Float, y: Float, size: Float, color: Int = white) {
        fill(color); paint.textSize = u * size
        c.drawText(value, x, y + u * size * 0.35f, paint)
    }

    /** dono taraf tirchhi patti */
    private fun plate(c: Canvas, x: Float, y: Float, halfW: Float, halfH: Float, color: Int = panel) {
        val cut = halfH * 0.7f
        path.reset()
        path.moveTo(x - halfW + cut, y - halfH); path.lineTo(x + halfW, y - halfH)
        path.lineTo(x + halfW - cut, y + halfH); path.lineTo(x - halfW, y + halfH); path.close()
        fill(color); c.drawPath(path, paint)
    }

    private fun hexagon(c: Canvas, s: FloatArray, color: Int, edge: Int) {
        path.reset()
        for (i in 0..5) {
            val a = i * PI.toFloat() / 3
            val x = s[0] + cos(a) * s[2]; val y = s[1] + sin(a) * s[2]
            if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        path.close()
        fill(color); c.drawPath(path, paint)
        line(edge, 0.06f); c.drawPath(path, paint)
    }

    /** har button ka apna nishaan (tasveer ki zaroorat nahi) */
    private fun icon(c: Canvas, key: Key, s: FloatArray) {
        val x = s[0]; val y = s[1]; val r = s[2]
        fun at(vararg p: Float, close: Boolean = false) {
            path.reset()
            path.moveTo(x + p[0] * r, y + p[1] * r)
            for (i in 2 until p.size step 2) path.lineTo(x + p[i] * r, y + p[i + 1] * r)
            if (close) path.close()
            c.drawPath(path, paint)
        }
        line(white, 0.09f)
        when (key) {
            Key.FIRE -> { fill(white); at(0.12f, -0.58f, -0.34f, 0.08f, -0.02f, 0.08f, -0.14f, 0.58f, 0.36f, -0.12f, 0.04f, -0.12f, close = true) }
            Key.SCOPE -> {
                c.drawCircle(x, y, r * 0.36f, paint)
                at(-0.62f, 0f, -0.2f, 0f); at(0.2f, 0f, 0.62f, 0f); at(0f, -0.62f, 0f, -0.2f); at(0f, 0.2f, 0f, 0.62f)
            }
            Key.RUN -> { at(-0.45f, 0.05f, 0f, -0.4f, 0.45f, 0.05f); at(-0.45f, 0.45f, 0f, 0f, 0.45f, 0.45f); at(0f, -0.4f, 0f, -0.65f) }
            Key.JUMP -> { at(-0.4f, -0.05f, 0f, -0.45f, 0.4f, -0.05f); at(-0.4f, 0.35f, 0f, -0.05f, 0.4f, 0.35f) }
            Key.SIT -> { c.drawCircle(x, y - r * 0.35f, r * 0.14f, paint); at(-0.05f, -0.12f, -0.2f, 0.2f, 0.25f, 0.2f, 0.15f, 0.55f) }
            Key.LIE -> { c.drawCircle(x + r * 0.42f, y, r * 0.14f, paint); at(-0.55f, 0.18f, 0.2f, 0.12f); at(-0.55f, 0.36f, 0.55f, 0.36f) }
            Key.RELOAD -> {
                box.set(x - r * 0.4f, y - r * 0.4f, x + r * 0.4f, y + r * 0.4f)
                c.drawArc(box, -30f, 290f, false, paint)
                fill(white); at(0.18f, -0.58f, 0.6f, -0.4f, 0.22f, -0.14f, close = true)
            }
            Key.PICK -> { at(0f, -0.5f, 0f, 0.12f); at(-0.25f, -0.12f, 0f, 0.15f, 0.25f, -0.12f); at(-0.45f, 0.18f, -0.45f, 0.45f, 0.45f, 0.45f, 0.45f, 0.18f) }
            Key.EXIT -> { at(-0.4f, -0.4f, 0.4f, 0.4f); at(0.4f, -0.4f, -0.4f, 0.4f) }
            else -> {}
        }
    }

    private fun button(c: Canvas, key: Key, w: Float, h: Float, on: Boolean, accent: Int = teal) {
        val s = spot(key, w, h)
        hexagon(c, s, if (on) (accent and 0x00FFFFFF) or (0xD0 shl 24) else panel, accent)
        icon(c, key, s)
    }

    private fun gunShape(c: Canvas, gun: Int, x: Float, y: Float, color: Int = white) {
        fill(color)
        val n = u * 0.07f
        fun r(a: Float, b: Float, d: Float, e: Float) = c.drawRect(x + a * n, y + b * n, x + d * n, y + e * n, paint)
        when (gun) {
            0 -> { r(-4f, -3f, 4f, -0.8f); r(-3.5f, -0.8f, -1.2f, 3f) }
            1 -> { r(-8f, -2f, 5f, 0.3f); r(5f, -1.4f, 9f, -0.4f); r(-9f, -1.5f, -6f, 2f); r(-0.5f, 0.3f, 1.8f, 4f); r(-4f, 0.3f, -2.5f, 2.5f) }
            2 -> { r(-7f, -2f, 9f, -0.6f); r(0f, -0.6f, 6f, 0.8f); r(-9f, -1.6f, -5f, 1.6f); r(-4f, -0.6f, -2.6f, 2.4f) }
            3 -> { r(-5f, -2.2f, 6f, 0.4f); r(6f, -1.5f, 8f, -0.5f); r(1f, 0.4f, 2.8f, 4.5f); r(-4f, 0.4f, -2f, 3f) }
            4 -> { r(-9f, -1.2f, 4f, 0.6f); r(4f, -0.9f, 10f, -0.2f); r(-4f, -3.4f, 2f, -2f); r(-3f, -2f, -2f, -1.2f); r(-4f, 0.6f, -2.5f, 3f) }
            else -> { r(-7f, -0.8f, -2f, 0.8f); r(-2.4f, -2f, -1.4f, 2f); r(-1.4f, -0.9f, 6f, 0.5f); r(6f, -0.5f, 8f, 0.2f) }
        }
    }

    private fun minimap(c: Canvas, s: HudState) {
        val r = u * 1.4f
        val cx = u * 1.65f
        val cy = u * 1.65f
        val k = r / s.mapSize
        fill(panel); c.drawCircle(cx, cy, r, paint)
        fill(0xFF8EA0B8.toInt())
        for (p in s.places) c.drawRect(cx + p.x * k - u * 0.07f, cy + p.z * k - u * 0.07f, cx + p.x * k + u * 0.07f, cy + p.z * k + u * 0.07f, paint)
        line(teal, 0.05f); c.drawCircle(cx, cy, minOf(s.zone * k, r), paint)
        line(amber, 0.07f); c.drawCircle(cx, cy, r, paint)
        val px = cx + s.x * k; val py = cy + s.z * k
        line(amber, 0.07f); c.drawLine(px, py, px + sin(s.yaw) * u * 0.42f, py + cos(s.yaw) * u * 0.42f, paint)
        fill(white); c.drawCircle(px, py, u * 0.12f, paint)
        val near = s.places.minByOrNull { hypot(s.x - it.x, s.z - it.z) }
        if (near != null && hypot(s.x - near.x, s.z - near.z) < 45f) {
            plate(c, cx, cy + r + u * 0.45f, u * 1.5f, u * 0.28f)
            text(c, near.name, cx, cy + r + u * 0.45f, 0.34f)
        }
    }

    /** upar ki disha-patti; yaw 0 = dakshin (+z) */
    private fun compass(c: Canvas, mid: Float, yaw: Float) {
        plate(c, mid, u * 0.55f, u * 3.2f, u * 0.32f)
        val heading = ((180 - yaw * 180 / PI.toFloat()) % 360 + 360) % 360  // 0 = uttar
        val names = mapOf(0 to "N", 45 to "NE", 90 to "E", 135 to "SE", 180 to "S", 225 to "SW", 270 to "W", 315 to "NW")
        for (deg in 0 until 360 step 15) {
            var off = deg - heading
            if (off > 180) off -= 360; if (off < -180) off += 360
            if (kotlin.math.abs(off) > 70) continue
            val x = mid + off / 70 * u * 2.7f
            val name = names[deg]
            if (name != null) text(c, name, x, u * 0.55f, 0.34f, if (deg % 90 == 0) white else 0xFF9FB0C8.toInt())
            else { line(0xFF6F809A.toInt(), 0.03f); c.drawLine(x, u * 0.43f, x, u * 0.67f, paint) }
        }
        fill(amber); c.drawRect(mid - u * 0.03f, u * 0.86f, mid + u * 0.03f, u * 1.05f, paint)
        text(c, "${heading.roundToInt() % 360}°", mid, u * 1.3f, 0.28f, amber)
    }

    fun draw(c: Canvas, w: Float, h: Float, s: HudState) {
        u = h / 10f
        val midX = w / 2
        val midY = h / 2
        if (s.outside || s.hurt) {  // chot ya zone ke bahar: kinare laal
            line(0x66FF4D5A, 0.8f); c.drawRect(0f, 0f, w, h, paint)
        }
        val level = s.scopeLevel
        if (s.scope && level >= 2) {
            val r = h * (if (level == 2) 0.47f else 0.45f)
            path.reset(); path.fillType = Path.FillType.EVEN_ODD
            path.addRect(0f, 0f, w, h, Path.Direction.CW); path.addCircle(midX, midY, r, Path.Direction.CW)
            fill(if (level == 2) 0x8C000000.toInt() else 0xF6000000.toInt()); c.drawPath(path, paint)
            path.fillType = Path.FillType.WINDING
            line(0xFF10141C.toInt(), 0.12f); c.drawCircle(midX, midY, r, paint)
            line(0xFF000000.toInt(), 0.03f)
            when (level) {
                2 -> { line(red, 0.04f); c.drawCircle(midX, midY, u * 0.45f, paint); fill(red); c.drawCircle(midX, midY, u * 0.05f, paint) }
                3 -> {  // 4x: teer jaisa nishaan aur neeche doori ke nishaan
                    c.drawLine(midX - r, midY, midX - u, midY, paint); c.drawLine(midX + u, midY, midX + r, midY, paint)
                    line(red, 0.05f); c.drawLine(midX - u * 0.25f, midY + u * 0.3f, midX, midY, paint); c.drawLine(midX, midY, midX + u * 0.25f, midY + u * 0.3f, paint)
                    line(0xFF000000.toInt(), 0.03f)
                    for (i in 1..4) c.drawLine(midX - u * (0.5f - i * 0.08f), midY + u * (0.3f + i * 0.55f), midX + u * (0.5f - i * 0.08f), midY + u * (0.3f + i * 0.55f), paint)
                }
                else -> {  // 8x: baarik jaali
                    c.drawLine(midX - r, midY, midX + r, midY, paint); c.drawLine(midX, midY - r, midX, midY + r, paint)
                    for (i in -8..8) if (i != 0) {
                        c.drawLine(midX + i * u * 0.4f, midY - u * 0.12f, midX + i * u * 0.4f, midY + u * 0.12f, paint)
                        c.drawLine(midX - u * 0.12f, midY + i * u * 0.4f, midX + u * 0.12f, midY + i * u * 0.4f, paint)
                    }
                    fill(red); c.drawCircle(midX, midY, u * 0.05f, paint)
                }
            }
        } else if (s.scope && level == 1) {
            line(0xFF10141C.toInt(), 0.16f); c.drawCircle(midX, midY, u * 1.1f, paint)
            fill(red); c.drawCircle(midX, midY, u * 0.08f, paint)
        } else {
            line(teal, 0.05f)
            for ((dx, dy) in listOf(1f to 0f, -1f to 0f, 0f to 1f, 0f to -1f))
                c.drawLine(midX + dx * u * 0.14f, midY + dy * u * 0.14f, midX + dx * u * 0.36f, midY + dy * u * 0.36f, paint)
            fill(white); c.drawCircle(midX, midY, u * 0.035f, paint)
        }
        if (s.locked) {  // aim lock laga
            line(red, 0.06f); c.drawCircle(midX, midY, u * 0.42f, paint)
        }
        if (s.marker > 0) {
            line(if (s.marker == 2) red else white, 0.08f)
            for ((dx, dy) in listOf(1f to 1f, -1f to 1f, 1f to -1f, -1f to -1f))
                c.drawLine(midX + dx * u * 0.2f, midY + dy * u * 0.2f, midX + dx * u * 0.48f, midY + dy * u * 0.48f, paint)
        }

        // joystick
        val cx = if (s.stickX >= 0) s.stickX else u * 2.4f
        val cy = if (s.stickX >= 0) s.stickY else h - u * 2.5f
        line(0x88F4F8FF.toInt(), 0.05f); c.drawCircle(cx, cy, u * 1.4f, paint)
        if (s.run || s.moveX != 0f || s.moveZ != 0f) {  // chalte waqt lehar
            val wave = (System.currentTimeMillis() % 700) / 700f
            line(teal, 0.06f * (1f - wave) + 0.01f); c.drawCircle(cx, cy, u * (0.6f + wave * 0.9f), paint)
        }
        button(c, Key.RUN, w, h, s.run, amber)
        if (s.ping >= 0) text(c, "PING ${s.ping} ms", w - u * 2.4f, u * 1.6f, 0.28f, if (s.ping < 150) teal else amber)
        hexagon(c, floatArrayOf(cx + s.moveX * u, cy + s.moveZ * u, u * 0.6f), 0x9927E0C4.toInt(), teal)

        minimap(c, s)
        if (s.banner.isNotEmpty()) text(c, s.banner, midX, u * 3.1f, 0.6f)
        compass(c, midX, s.yaw)
        // upar daayein: kitne bache, kitne maare, zone
        for ((i, pair) in listOf("BACHE" to "${s.left}", "KILLS" to "${s.kills}", "ZONE" to "${s.zone}m").withIndex()) {
            val x = w - u * (6.0f - i * 1.8f)
            plate(c, x, u * 0.7f, u * 0.86f, u * 0.5f)
            text(c, pair.first, x, u * 0.45f, 0.24f, amber)
            text(c, pair.second, x, u * 0.88f, 0.42f)
        }
        if (s.outside) { plate(c, midX, u * 2.1f, u * 2.8f, u * 0.36f, 0xD0B3202C.toInt()); text(c, "SAFE ZONE ME JAO!", midX, u * 2.1f, 0.4f) }

        button(c, Key.FIRE, w, h, s.firing, amber)
        button(c, Key.SCOPE, w, h, s.scope)
        button(c, Key.JUMP, w, h, false)
        button(c, Key.SIT, w, h, s.stance == 1)
        button(c, Key.LIE, w, h, s.stance == 2)
        button(c, Key.RELOAD, w, h, s.reload > 0, amber)
        button(c, Key.PICK, w, h, s.near >= 0, amber)
        button(c, Key.EXIT, w, h, false, red)

        val med = spot(Key.MED, w, h)
        hexagon(c, med, panel, if (s.meds > 0) teal else 0xFF4A5568.toInt())
        fill(red); c.drawRect(med[0] - u * 0.1f, med[1] - u * 0.34f, med[0] + u * 0.1f, med[1] + u * 0.2f, paint)
        c.drawRect(med[0] - u * 0.27f, med[1] - u * 0.17f, med[0] + u * 0.27f, med[1] + u * 0.03f, paint)
        text(c, "x${s.meds}", med[0], med[1] + u * 0.4f, 0.26f)
        if (s.heal > 0) { plate(c, midX, h - u * 3.2f, u * 1.8f, u * 0.3f); text(c, "ILAAJ ${s.heal - 1}%", midX, h - u * 3.2f, 0.34f, teal) }

        // chaar slot: do badi bandook, pistol, chaaku
        for (i in 0..3) {
            val at = spot(listOf(Key.SLOT1, Key.SLOT2, Key.SLOT3, Key.SLOT4)[i], w, h)
            plate(c, at[0], at[1], u * 0.72f, u * 0.55f, if (i == s.cur) 0xD0A86A00.toInt() else panel)
            val g = s.slotGun(i)
            if (g < 0) text(c, "KHAALI", at[0], at[1], 0.2f, 0xFF6F809A.toInt())
            else {
                gunShape(c, g, at[0], at[1] - u * 0.12f, if (i == s.cur) white else 0xFF9FB0C8.toInt())
                text(c, if (s.slotScope(i) > 0) SCOPE_NAMES[s.slotScope(i).coerceAtMost(4)] else GUN_NAMES[g].substringBefore(' '), at[0], at[1] + u * 0.34f, 0.19f)
            }
        }
        // chalu bandook: naam aur goliyan
        val top = h - u * 2.35f
        plate(c, midX, top, u * 1.9f, u * 0.4f)
        text(c, GUN_NAMES[s.gun], midX - u * 0.75f, top, 0.28f, amber)
        if (s.reload > 0) {
            text(c, "RELOAD ${s.reload}%", midX + u * 0.85f, top, 0.28f, amber)
        } else if (s.gun < 5) {
            text(c, "${s.clip}", midX + u * 0.65f, top, 0.55f, if (s.clip == 0) red else white)
            text(c, "/ ${s.reserve}", midX + u * 1.35f, top + u * 0.04f, 0.28f, 0xFF9FB0C8.toInt())
        }
        if (s.near >= 0 && !s.scope) {
            val g = if (s.near <= 2) s.near else if (s.near == 7) 3 else 4
            plate(c, midX, h * 0.27f, u * 3f, u * 0.4f)
            gunShape(c, g, midX - u * 2.2f, h * 0.27f)
            text(c, "UTHAO: ${GUN_NAMES[g]}", midX + u * 0.6f, h * 0.27f, 0.3f, teal)
        }

        // HP: das charge cell
        val cells = (s.hp.coerceIn(0, 100) + 9) / 10
        for (i in 0 until 10) plate(c, midX - u * 2.07f + i * u * 0.46f, h - u * 0.35f, u * 0.24f, u * 0.17f,
            if (i >= cells) 0x66324058 else if (s.hp > 35) teal else red)
        text(c, "${s.hp}", midX + u * 2.85f, h - u * 0.35f, 0.38f, if (s.hp > 35) white else red)
    }
}
