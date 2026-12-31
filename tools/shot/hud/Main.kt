import com.neolab.zonebattle.*
import android.graphics.Canvas
import java.io.File
import javax.imageio.ImageIO

fun main() {
    val image = ImageIO.read(File("/tmp/shot/play.png"))
    val out = java.awt.image.BufferedImage(image.width, image.height, java.awt.image.BufferedImage.TYPE_INT_RGB)
    val g = out.createGraphics()
    g.drawImage(image, 0, 0, null)
    g.setRenderingHint(java.awt.RenderingHints.KEY_ANTIALIASING, java.awt.RenderingHints.VALUE_ANTIALIAS_ON)
    val s = HudState().apply {
        hp = 70; gun = 1; clip = 24; reserve = 60; owned = 3; left = 37; kills = 2; zone = 64; z = 4f; yaw = 3.14159f
        places = listOf(Place("Beech Bazaar", 0f, 0f), Place("Jungle Basti", 0f, 60f), Place("Patthar Tila", -60f, 0f))
    }
    HudPainter().draw(Canvas(g), image.width.toFloat(), image.height.toFloat(), s)
    ImageIO.write(out, "png", File("/tmp/shot/hud.png"))
}
