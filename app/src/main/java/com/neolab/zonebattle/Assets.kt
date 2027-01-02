package com.neolab.zonebattle

import android.content.Context
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.security.MessageDigest
import java.util.concurrent.TimeUnit

/**
 * Bhaari files APK me nahi hoti: pehli baar server se utarti hain, phir phone me rehti hain.
 * remote.txt (build.gradle banata hai): pehli line commit, phir "naam size sha256".
 * remote.txt na ho (local build) to sab kuch APK ke andar se hi aata hai.
 */
object Assets {
    class Item(val name: String, val size: Long, val hash: String)

    private const val REPO = "ironman85959-sudo/mobestra-charger"
    private const val PATH = "app/src/main/assets"
    private var commit = ""
    private var items = listOf<Item>()

    private fun folder(context: Context) = File(context.filesDir, "dl").apply { mkdirs() }

    /** naam me hash, taaki game update par sirf badli hui file dobara utre */
    private fun local(context: Context, item: Item) = File(folder(context), item.hash.take(16) + "-" + item.name)

    fun missing(context: Context): List<Item> {
        val lines = try {
            context.assets.open("remote.txt").bufferedReader().use { it.readLines() }
        } catch (e: IOException) {
            return emptyList()
        }
        commit = lines.first()
        items = lines.drop(1).filter { it.isNotBlank() }.map { val p = it.split(" "); Item(p[0], p[1].toLong(), p[2]) }
        val wanted = items.map { local(context, it).name }.toSet()
        folder(context).listFiles()?.forEach { if (it.name.removeSuffix(".part") !in wanted) it.delete() }  // purani files
        return items.filter { local(context, it).length() != it.size }
    }

    fun open(context: Context, name: String): InputStream {
        val item = items.firstOrNull { it.name == name } ?: return context.assets.open(name)
        return FileInputStream(local(context, item))
    }

    /** teen server; ek fail ho to agla. Adhoora download wahin se aage badhta hai. */
    private fun mirrors(name: String) = listOf(
        "https://raw.githubusercontent.com/$REPO/$commit/$PATH/$name",
        "https://github.com/$REPO/raw/$commit/$PATH/$name",
        "https://cdn.jsdelivr.net/gh/$REPO@$commit/$PATH/$name",
    )

    /** background thread se bulao. progress: 0..100 */
    fun download(context: Context, wanted: List<Item>, progress: (Int) -> Unit) {
        val client = OkHttpClient.Builder().connectTimeout(15, TimeUnit.SECONDS).readTimeout(30, TimeUnit.SECONDS).build()
        val total = wanted.sumOf { it.size }.coerceAtLeast(1)
        var finished = 0L
        var shown = -1
        for (item in wanted) {
            val target = local(context, item)
            val part = File(target.path + ".part")
            var error: Exception? = null
            for (url in mirrors(item.name) + mirrors(item.name)) {
                try {
                    if (part.length() >= item.size) part.delete()
                    val from = part.length()
                    val request = Request.Builder().url(url).header("Accept-Encoding", "identity")
                    if (from > 0) request.header("Range", "bytes=$from-")
                    client.newCall(request.build()).execute().use { response ->
                        if (!response.isSuccessful) throw IOException("HTTP ${response.code}")
                        var have = if (response.code == 206) from else 0L
                        FileOutputStream(part, response.code == 206).use { out ->
                            val input = response.body!!.byteStream()
                            val buffer = ByteArray(64 * 1024)
                            while (true) {
                                val n = input.read(buffer)
                                if (n < 0) break
                                out.write(buffer, 0, n)
                                have += n
                                val percent = ((finished + have) * 100 / total).toInt().coerceAtMost(100)
                                if (percent != shown) { shown = percent; progress(percent) }
                            }
                        }
                    }
                    if (part.length() != item.size) throw IOException("adhoori file")
                    if (sha256(part) != item.hash) { part.delete(); throw IOException("file kharab aayi") }
                    if (!part.renameTo(target)) throw IOException("file save nahi hui")
                    error = null
                    break
                } catch (e: Exception) {
                    error = e
                }
            }
            error?.let { throw it }
            finished += item.size
        }
    }

    private fun sha256(file: File): String {
        val digest = MessageDigest.getInstance("SHA-256")
        file.inputStream().use { input ->
            val buffer = ByteArray(64 * 1024)
            while (true) { val n = input.read(buffer); if (n < 0) break; digest.update(buffer, 0, n) }
        }
        return digest.digest().joinToString("") { "%02x".format(it) }
    }
}
