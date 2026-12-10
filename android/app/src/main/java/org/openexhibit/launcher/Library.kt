package org.openexhibit.launcher

import android.graphics.Bitmap
import android.graphics.ImageDecoder
import android.util.AtomicFile
import android.content.Context
import android.net.Uri
import android.os.Environment
import android.provider.DocumentsContract
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.security.MessageDigest

data class Game(val id: String, val name: String, val path: String, val rule: Int = -1, val animation: Int = -1, val coverVersion: Long = 0)

class Library(private val context: Context) {
    private val prefs = context.getSharedPreferences("library", Context.MODE_PRIVATE)
    fun games(): List<Game> = runCatching {
        val data = JSONArray(prefs.getString("games", "[]"))
        (0 until data.length()).map { data.getJSONObject(it) }.map {
            Game(it.getString("id"), it.getString("name"), it.getString("path"), it.optInt("rule", -1), it.optInt("animation", -1), it.optLong("coverVersion", 0))
        }
    }.getOrDefault(emptyList())
    fun save(games: List<Game>) {
        val data = JSONArray()
        games.forEach { data.put(JSONObject().put("id", it.id).put("name", it.name).put("path", it.path).put("rule", it.rule).put("animation", it.animation).put("coverVersion", it.coverVersion)) }
        check(prefs.edit().putString("games", data.toString()).commit()) { "Не удалось сохранить библиотеку" }
    }
    fun saves(game: Game): File = File(context.filesDir, "profiles/${game.id}").apply { mkdirs() }
    private fun coverFile(game: Game) = File(saves(game), "cover.webp")
    private fun decodeCover(source: ImageDecoder.Source, maxSide: Int): Bitmap =
        ImageDecoder.decodeBitmap(source) { decoder, info, _ ->
            val ratio = minOf(1f, maxSide.toFloat() / maxOf(info.size.width, info.size.height))
            decoder.setTargetSize(maxOf(1, (info.size.width * ratio).toInt()), maxOf(1, (info.size.height * ratio).toInt()))
            decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
        }
    fun importCover(game: Game, uri: Uri): Game {
        val bitmap = decodeCover(ImageDecoder.createSource(context.contentResolver, uri), 1600)
        val atomic = AtomicFile(coverFile(game))
        try {
            val output = atomic.startWrite()
            try {
                check(bitmap.compress(Bitmap.CompressFormat.WEBP, 92, output)) { "Не удалось сохранить обложку" }
                atomic.finishWrite(output)
            } catch (error: Exception) {
                atomic.failWrite(output)
                throw error
            }
        } finally { bitmap.recycle() }
        return game.copy(coverVersion = maxOf(game.coverVersion + 1, System.currentTimeMillis()))
    }
    fun resetCover(game: Game): Game {
        AtomicFile(coverFile(game)).delete()
        return game.copy(coverVersion = maxOf(game.coverVersion + 1, System.currentTimeMillis()))
    }
    // Paths in OBAConfig.json use the same local, case-insensitive lookup as
    // the reference launcher. Never interpret preview as a URL or external path.
    private fun coverPath(root: File, relative: String): File? {
        val parts = relative.replace('\\', '/').split('/')
        if (parts.any { it.isEmpty() || it == "." || it == ".." }) return null
        val boundary = root.canonicalFile.toPath()
        var entry = root
        for (part in parts) {
            val children = entry.listFiles() ?: return null
            entry = children.firstOrNull { it.name == part }
                ?: children.firstOrNull { it.name.equals(part, ignoreCase = true) }
                ?: return null
            if (!entry.canonicalFile.toPath().startsWith(boundary)) return null
        }
        return entry.takeIf { it.isFile }
    }
    private fun configuredCover(game: Game): File? = try {
        val root = File(game.path)
        val config = coverPath(root, "OBAConfig.json")
        if (config == null) null else {
            val text = config.inputStream().buffered().use { input ->
                val bytes = ByteArray(1024 * 1024 + 1)
                var length = 0
                while (length < bytes.size) {
                    val count = input.read(bytes, length, bytes.size - length)
                    if (count < 0) break
                    length += count
                }
                require(length < bytes.size) { "OBAConfig.json exceeds 1 MiB" }
                String(bytes, 0, length, Charsets.UTF_8).removePrefix("\uFEFF")
            }
            val preview = JSONObject(text).opt("preview") as? String
            if (preview.isNullOrEmpty()) null else coverPath(root, preview)
        }
    } catch (_: Exception) { null }
    fun loadCover(game: Game): Bitmap? {
        val custom = coverFile(game)
        try {
            if (custom.exists() || File(custom.path + ".bak").exists()) AtomicFile(custom).openRead().close()
        } catch (_: Exception) { /* Continue with configured/local cover. */ }
        val candidates = mutableListOf<File>()
        if (custom.isFile) candidates += custom
        configuredCover(game)?.let { candidates += it }
        val files = File(game.path).listFiles().orEmpty()
        for (name in listOf("cover.jpg", "cover.jpeg", "cover.png", "cover.webp", "folder.jpg", "poster.jpg", "poster.png")) {
            files.firstOrNull { it.isFile && it.name.equals(name, ignoreCase = true) }?.let { candidates += it }
        }
        for (file in candidates.distinctBy { it.absolutePath }) {
            try { return decodeCover(ImageDecoder.createSource(file), 800) }
            catch (_: Exception) { /* An unreadable image must not hide valid fallbacks. */ }
        }
        return null
    }
    fun folder(uri: Uri): File {
        require(uri.authority == "com.android.externalstorage.documents") { "Выберите папку во внутренней памяти или на SD-карте. Облачные папки пока не поддерживаются." }
        val parts = DocumentsContract.getTreeDocumentId(uri).split(':', limit = 2)
        require(parts.size == 2) { "Не удалось определить путь папки" }
        val volume = parts[0]
        require(volume == "primary" || volume.matches(Regex("[A-Za-z0-9-]+"))) { "Неизвестный накопитель" }
        val root = if (volume == "primary") Environment.getExternalStorageDirectory() else File("/storage/$volume")
        val directory = File(root, parts[1]).canonicalFile
        require(directory.toPath().startsWith(root.canonicalFile.toPath())) { "Некорректный путь" }
        return directory
    }
    fun add(directory: File): Game {
        validate(directory)
        val path = directory.canonicalPath
        val id = MessageDigest.getInstance("SHA-256").digest(path.toByteArray()).joinToString("") { "%02x".format(it) }
        return Game(id, directory.name, path)
    }
    fun validate(directory: File) {
        require(directory.isDirectory && directory.canRead()) { "Нет доступа к папке. Разрешите доступ к файлам в настройках Android." }
        require(File(directory,"rld/def.rld").isFile && File(directory,"res").isDirectory) {
            "Выберите корневую папку ExHIBIT-игры: в ней должны быть rld/def.rld и res. Ресурсы архивов сначала нужно распаковать."
        }
    }
}
