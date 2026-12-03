package dev.thorraider.tr456

import android.content.Context
import android.net.Uri
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

object SaveFiles {
    /** Size of `savegame.dat` in build 19923088. The slot layout is not decoded yet, so files are checked by size. */
    const val FILE_SIZE = 4_049_412
    const val GAME_ID = "76561197960287930"
    private const val KEEP_BACKUPS = 5

    fun file(settings: Settings): File = File(settings.dataDir, "AppData/Roaming/TRX2/$GAME_ID/savegame.dat")

    /** Short description of a save file's contents for the UI. */
    fun describeData(data: ByteArray): String = "save file (%.1f MB)".format(data.size / 1e6)

    fun validate(data: ByteArray): String? =
        if (data.size != FILE_SIZE) "Not a Tomb Raider IV-VI Remastered save file (unexpected size ${data.size})" else null

    fun describe(f: File): String {
        if (!f.isFile) return "No save file yet"
        return "changed ${SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.getDefault()).format(Date(f.lastModified()))}"
    }

    fun write(settings: Settings, data: ByteArray): String {
        validate(data)?.let { return it }
        val f = file(settings)
        f.parentFile?.mkdirs()
        if (f.isFile) {
            val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date())
            f.copyTo(File(f.parentFile, "savegame.dat.bak-$stamp"), overwrite = true)
            f.parentFile?.listFiles { x -> x.name.startsWith("savegame.dat.bak-") }
                ?.sortedByDescending { it.name }?.drop(KEEP_BACKUPS)?.forEach { it.delete() }
        }
        val tmp = File(f.parentFile, "savegame.dat.tmp")
        tmp.writeBytes(data)
        if (!tmp.renameTo(f)) {
            f.writeBytes(data)
            tmp.delete()
        }
        return "Imported ${SaveFiles.describeData(data)} (old file backed up)"
    }

    fun import(context: Context, settings: Settings, uri: Uri): String {
        val data = context.contentResolver.openInputStream(uri)?.use { it.readBytes() } ?: return "Could not read the file"
        return write(settings, data)
    }

    fun export(context: Context, settings: Settings, uri: Uri): String {
        val f = file(settings)
        if (!f.isFile) return "No save file to export"
        context.contentResolver.openOutputStream(uri, "w")?.use { it.write(f.readBytes()) } ?: return "Could not write the file"
        return "Exported the save file"
    }
}
