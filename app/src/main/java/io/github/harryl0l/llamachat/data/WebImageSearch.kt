package io.github.harryl0l.llamachat.data

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder

/** One image search result: a small picture for the chat, a large one for the full-screen view. */
data class WebImage(
    val thumb: String,
    val full: String,
    val title: String,
    /** author / creator, "" if unknown */
    val credit: String,
    /** e.g. "CC BY-SA 4.0", "Public domain" */
    val license: String,
    /** the image's page at its source (credit, license, details) */
    val page: String,
    /** "Wikimedia Commons", "Flickr", … */
    val source: String,
) {
    fun toJson(): JSONObject = JSONObject()
        .put("thumb", thumb).put("full", full).put("title", title).put("credit", credit)
        .put("license", license).put("page", page).put("source", source)

    companion object {
        fun fromJson(o: JSONObject) = WebImage(
            o.optString("thumb"), o.optString("full"), o.optString("title"), o.optString("credit"),
            o.optString("license"), o.optString("page"), o.optString("source"),
        )
    }
}

/**
 * Image search. Only the search words are sent.
 * - Free, keyless, privacy-respecting: Wikimedia Commons and Openverse (WordPress's open-image
 *   search). Good for animals, plants, places, objects, art, landmarks, well-known people; weak for
 *   shop products, memes and recent news.
 * - Optional, with the user's own SerpApi key: Google Images results (free plan: 250 searches a
 *   month). The free sources still fill in, and take over if SerpApi fails (limit reached, offline).
 */
object WebImageSearch {
    // Wikimedia asks API clients to identify themselves; a generic name, no personal details
    private const val USER_AGENT = "LlamaChat/1.0 (Android on-device chat app; image search)"

    private fun get(url: String, timeoutMs: Int = 15_000): String {
        val c = URL(url).openConnection() as HttpURLConnection
        c.setRequestProperty("User-Agent", USER_AGENT)
        c.setRequestProperty("Accept", "application/json")
        c.connectTimeout = timeoutMs
        c.readTimeout = timeoutMs
        try {
            val code = c.responseCode
            if (code == 429) error("The image search is busy (too many requests); try again in a minute")
            if (code !in 200..299) error("Image search failed (HTTP $code)")
            return c.inputStream.bufferedReader().use { it.readText() }
        } finally {
            c.disconnect()
        }
    }

    private fun enc(s: String) = URLEncoder.encode(s, "UTF-8")
    private fun stripHtml(s: String) = s.replace(Regex("<[^>]*>"), "").replace("&amp;", "&").replace("&quot;", "\"").trim()

    private fun wikimedia(query: String, limit: Int): List<WebImage> {
        val url = "https://commons.wikimedia.org/w/api.php?action=query&format=json&formatversion=2" +
            "&generator=search&gsrnamespace=6&gsrlimit=$limit&gsrsearch=" + enc("$query filetype:bitmap") +
            "&prop=imageinfo&iiprop=url%7Csize%7Cmime%7Cextmetadata&iiextmetadatafilter=LicenseShortName%7CArtist%7CObjectName" +
            "&iiurlwidth=400"
        val pages = JSONObject(get(url)).optJSONObject("query")?.optJSONArray("pages") ?: return emptyList()
        // generator results come unordered; "index" is the search rank
        val ranked = (0 until pages.length()).map { pages.getJSONObject(it) }.sortedBy { it.optInt("index", 999) }
        return ranked.mapNotNull { p ->
            val ii = p.optJSONArray("imageinfo")?.optJSONObject(0) ?: return@mapNotNull null
            val mime = ii.optString("mime")
            if (mime !in setOf("image/jpeg", "image/png", "image/webp")) return@mapNotNull null
            val thumb = ii.optString("thumburl").ifEmpty { return@mapNotNull null }
            val width = ii.optInt("width")
            // a 1600 px version from the same thumbnail service (originals can be 20+ MB)
            val full = if (width > 1600 && thumb.contains("/400px-")) thumb.replace("/400px-", "/1600px-") else ii.optString("url")
            val meta = ii.optJSONObject("extmetadata")
            fun meta(k: String) = stripHtml(meta?.optJSONObject(k)?.optString("value") ?: "")
            val title = meta("ObjectName").ifEmpty {
                p.optString("title").removePrefix("File:").substringBeforeLast('.').replace('_', ' ')
            }
            WebImage(thumb, full, title, meta("Artist").take(80), meta("LicenseShortName"), ii.optString("descriptionurl"), "Wikimedia Commons")
        }
    }

    private fun openverse(query: String, limit: Int): List<WebImage> {
        val url = "https://api.openverse.org/v1/images/?page_size=$limit&mature=false&q=" + enc(query)
        val results = JSONObject(get(url)).optJSONArray("results") ?: JSONArray()
        return (0 until results.length()).mapNotNull { i ->
            val r = results.getJSONObject(i)
            val full = r.optString("url").ifEmpty { return@mapNotNull null }
            val lic = r.optString("license")
            val license = when (lic) {
                "" -> ""
                "cc0" -> "CC0"
                "pdm" -> "Public domain"
                else -> "CC ${lic.uppercase()} ${r.optString("license_version")}".trim()
            }
            WebImage(
                r.optString("thumbnail").ifEmpty { full }, full, r.optString("title").ifEmpty { query },
                r.optString("creator"), license, r.optString("foreign_landing_url"),
                r.optString("source").replaceFirstChar { it.uppercase() }.ifEmpty { "Openverse" },
            )
        }
    }

    private fun googleImages(query: String, key: String, limit: Int): List<WebImage> {
        val url = "https://serpapi.com/search.json?engine=google_images&safe=active&q=" + enc(query) + "&api_key=" + enc(key)
        val o = JSONObject(get(url, 30_000))
        o.optString("error").takeIf { it.isNotEmpty() }?.let { error("Google Images (SerpApi): $it") }
        val results = o.optJSONArray("images_results") ?: JSONArray()
        return (0 until minOf(results.length(), limit)).mapNotNull { i ->
            val r = results.getJSONObject(i)
            val full = r.optString("original").ifEmpty { return@mapNotNull null }
            WebImage(
                r.optString("thumbnail").ifEmpty { full }, full, r.optString("title"),
                "", "", r.optString("link"), r.optString("source").ifEmpty { "Google Images" },
            )
        }
    }

    /** Where results come from, for the chat ("Google Images", "Wikimedia Commons & Openverse"). */
    fun sourcesLabel(serpApiKey: String) = if (serpApiKey.isNotBlank()) "Google Images" else "Wikimedia Commons & Openverse"

    /**
     * With a SerpApi key: Google Images first, the free sources after. Without: the two free
     * sources interleaved (best of each first). Duplicates removed; fails only if every source fails.
     */
    suspend fun search(query: String, serpApiKey: String = "", limit: Int = 12): List<WebImage> = withContext(Dispatchers.IO) {
        coroutineScope {
            val g = if (serpApiKey.isNotBlank()) async { runCatching { googleImages(query, serpApiKey.trim(), limit) } } else null
            val a = async { runCatching { wikimedia(query, limit) } }
            val b = async { runCatching { openverse(query, limit) } }
            val rg = g?.await()
            val ra = a.await()
            val rb = b.await()
            if ((rg == null || rg.isFailure) && ra.isFailure && rb.isFailure) throw (rg?.exceptionOrNull() ?: ra.exceptionOrNull()!!)
            val out = mutableListOf<WebImage>()
            val seen = HashSet<String>()
            fun add(img: WebImage) { if (seen.add(img.full.substringAfterLast('/').lowercase())) out += img }
            rg?.getOrNull()?.forEach(::add)
            val la = ra.getOrDefault(emptyList())
            val lb = rb.getOrDefault(emptyList())
            for (i in 0 until maxOf(la.size, lb.size)) listOfNotNull(la.getOrNull(i), lb.getOrNull(i)).forEach(::add)
            out.take(limit)
        }
    }

    /** Downloads [url] into [target] (once; reused if already there). */
    suspend fun download(url: String, target: File): File = withContext(Dispatchers.IO) {
        if (target.length() > 0) return@withContext target
        target.parentFile?.mkdirs()
        val tmp = File(target.path + ".part")
        val c = URL(url).openConnection() as HttpURLConnection
        c.setRequestProperty("User-Agent", USER_AGENT)
        c.connectTimeout = 15_000
        c.readTimeout = 30_000
        try {
            if (c.responseCode !in 200..299) error("Couldn't load the image (HTTP ${c.responseCode})")
            c.inputStream.use { input -> tmp.outputStream().use { input.copyTo(it) } }
        } finally {
            c.disconnect()
        }
        if (!tmp.renameTo(target)) error("Couldn't store the image")
        target
    }

    /** A cache file name for a URL. */
    fun cacheName(url: String): String =
        java.security.MessageDigest.getInstance("SHA-1").digest(url.toByteArray())
            .joinToString("") { "%02x".format(it) }
}

/** Requests like "show me photos of a snow leopard" → "a snow leopard"; null if it isn't one. */
fun imageSearchQueryOf(text: String): String? {
    val m = Regex(
        """^\s*(?:please\s+|can you\s+|could you\s+)?(?:show|find|search|get|give)(?:\s+me)?\s+""" +
            """(?:some\s+|a few\s+|more\s+|a\s+)?(?:photos?|pictures?|pics|images?)\s*(?:of|for|about|showing)?\s*(.*?)[\s.!?]*$""",
        RegexOption.IGNORE_CASE,
    ).find(text) ?: return null
    return m.groupValues[1].trim()
}

/** "this", "it", "these" … : the request is about an attached photo. */
fun refersToPhoto(query: String): Boolean =
    query.isBlank() || Regex("""^(?:this|these|that|those|it|the same|similar(?: ones)?|more)(?:\s+(?:one|ones|thing|things|photo|picture|image))?$""", RegexOption.IGNORE_CASE)
        .matches(query.trim())
