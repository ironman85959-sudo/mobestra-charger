// android.graphics ka chhota nakli roop (Java2D par), sirf HUD ka screenshot lene ke liye
@file:Suppress("unused")
package android.graphics
import java.awt.BasicStroke
import java.awt.Graphics2D
import java.awt.geom.*

class Typeface { companion object { val DEFAULT_BOLD = Typeface() } }
class RectF { var l = 0f; var t = 0f; var r = 0f; var b = 0f; fun set(a: Float, c: Float, d: Float, e: Float) { l = a; t = c; r = d; b = e } }
class Paint(flags: Int) {
    enum class Style { FILL, STROKE }
    enum class Align { CENTER }
    var textAlign = Align.CENTER; var typeface = Typeface.DEFAULT_BOLD
    var style = Style.FILL; var color = 0; var strokeWidth = 1f; var textSize = 12f
    companion object { const val ANTI_ALIAS_FLAG = 1 }
}
class Path {
    enum class Direction { CW }
    enum class FillType { EVEN_ODD, WINDING }
    val p = Path2D.Float()
    var fillType = FillType.WINDING
    fun reset() = p.reset()
    fun moveTo(x: Float, y: Float) = p.moveTo(x, y)
    fun lineTo(x: Float, y: Float) = p.lineTo(x, y)
    fun close() = p.closePath()
    fun addRect(a: Float, b: Float, c: Float, d: Float, dir: Direction) = p.append(Rectangle2D.Float(a, b, c - a, d - b), false)
    fun addCircle(x: Float, y: Float, r: Float, dir: Direction) = p.append(Ellipse2D.Float(x - r, y - r, 2 * r, 2 * r), false)
}
class Canvas(private val g: Graphics2D) {
    private fun paint(s: java.awt.Shape, p: Paint) {
        g.color = java.awt.Color(p.color, true)
        if (p.style == Paint.Style.FILL) g.fill(s) else { g.stroke = BasicStroke(p.strokeWidth); g.draw(s) }
    }
    fun drawRect(a: Float, b: Float, c: Float, d: Float, p: Paint) = paint(Rectangle2D.Float(a, b, c - a, d - b), p)
    fun drawCircle(x: Float, y: Float, r: Float, p: Paint) = paint(Ellipse2D.Float(x - r, y - r, 2 * r, 2 * r), p)
    fun drawLine(a: Float, b: Float, c: Float, d: Float, p: Paint) { g.color = java.awt.Color(p.color, true); g.stroke = BasicStroke(p.strokeWidth); g.draw(Line2D.Float(a, b, c, d)) }
    fun drawArc(r: RectF, start: Float, sweep: Float, center: Boolean, p: Paint) = paint(Arc2D.Float(r.l, r.t, r.r - r.l, r.b - r.t, -start, -sweep, Arc2D.OPEN), p)
    fun drawPath(path: Path, p: Paint) { path.p.windingRule = if (path.fillType == Path.FillType.EVEN_ODD) Path2D.WIND_EVEN_ODD else Path2D.WIND_NON_ZERO; paint(path.p, p) }
    fun drawText(s: String, x: Float, y: Float, p: Paint) {
        g.color = java.awt.Color(p.color, true); g.font = java.awt.Font("DejaVu Sans", java.awt.Font.BOLD, 1).deriveFont(p.textSize)
        g.drawString(s, x - g.fontMetrics.stringWidth(s) / 2f, y)
    }
}
