package io.github.harryl0l.llamachat.engine

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.io.File
import java.util.zip.ZipInputStream

/**
 * Offline Termux reference for the code tools (built by tools/termux-data/build-termux-data.sh into
 * assets/termux): every termux-packages recipe, the packaging guides, and the lists the linter
 * checks against (package names, TERMUX_PKG_* variables, termux_step_* functions, licenses).
 * Unpacked to files/termux-data on first use (again when the bundled data changes).
 */
class TermuxData(private val context: Context) {
    val dir: File = File(context.filesDir, "termux-data")
    private val mutex = Mutex()

    private fun asset(name: String): String = context.assets.open("termux/$name").bufferedReader().use { it.readText() }
    private fun list(name: String): Set<String> = asset(name).lines().map { it.trim() }.filter { it.isNotEmpty() }.toSet()

    val lists: TermuxLint.Lists by lazy {
        TermuxLint.Lists(list("packages.txt"), list("variables.txt"), list("steps.txt"), list("licenses.txt"), list("functions.txt"))
    }

    /** Unpacks the recipes and docs if needed; true when ready. */
    suspend fun ensure(): Boolean = mutex.withLock {
        withContext(Dispatchers.IO) {
            runCatching {
                val sources = asset("SOURCES.txt")
                val stamp = File(dir, "SOURCES.txt")
                if (stamp.isFile && stamp.readText() == sources) return@runCatching true
                dir.deleteRecursively()
                dir.mkdirs()
                ZipInputStream(context.assets.open("termux/recipes.zip").buffered()).use { zip ->
                    while (true) {
                        val e = zip.nextEntry ?: break
                        val out = File(dir, e.name).canonicalFile
                        if (!out.path.startsWith(dir.canonicalPath + File.separator) || e.isDirectory) continue
                        out.parentFile?.mkdirs()
                        out.outputStream().use { zip.copyTo(it) }
                    }
                }
                val docs = File(dir, "docs").apply { mkdirs() }
                context.assets.list("termux/docs")?.forEach { name ->
                    context.assets.open("termux/docs/$name").use { input -> File(docs, name).outputStream().use { input.copyTo(it) } }
                }
                stamp.writeText(sources) // last: a half-unpacked folder is redone next time
                true
            }.getOrDefault(false)
        }
    }
}

/** Finds the real recipe closest to an uploaded project, to show the model the right pattern. */
object RecipeFinder {
    private val DEPENDS = Regex("""(?m)^TERMUX_PKG_DEPENDS="([^"]*)"""")

    private fun marker(buildSystem: String, text: String): Boolean = when (buildSystem) {
        "cmake+ecm" -> "-DKDE_INSTALL_QMLDIR" in text || "download.kde.org" in text
        "cargo" -> "termux_setup_rust" in text && "cargo build" in text
        "go" -> "termux_setup_golang" in text
        "zig" -> "termux_setup_zig" in text
        "meson" -> "TERMUX_PKG_EXTRA_CONFIGURE_ARGS" in text && Regex("""-D\w+=(true|false|enabled|disabled)""").containsMatchIn(text)
        "autotools-no-configure" -> Regex("""^\s*(autoreconf|\./autogen\.sh)""", RegexOption.MULTILINE).containsMatchIn(text)
        "autotools" -> Regex("""--(enable|disable|with|without)-""").containsMatchIn(text) && "termux_setup_" !in text
        "cmake" -> Regex("""-D[A-Z0-9_]+=(ON|OFF)""").containsMatchIn(text) && "termux_setup_" !in text && "download.kde.org" !in text
        "make" -> "TERMUX_PKG_BUILD_IN_SRC=true" in text && ("TERMUX_PKG_EXTRA_MAKE_ARGS" in text || "termux_step_make()" in text) && "termux_setup_" !in text
        "python" -> "TERMUX_PKG_PYTHON_" in text || "pip install" in text
        else -> false
    }

    /**
     * The library's recipe for the same package if there is one, else the short recipe of the same
     * kind sharing the most dependencies. Reads [dir] (the unpacked library).
     */
    fun find(dir: File, facts: ProjectFacts): Pair<String, String>? {
        for (repo in listOf("packages", "x11-packages", "root-packages")) {
            val own = File(dir, "$repo/${facts.name}/build.sh")
            if (own.isFile) return "the current Termux recipe of ${facts.name}" to own.readText()
        }
        var best: Pair<String, String>? = null
        var bestScore = Double.NEGATIVE_INFINITY
        val deps = facts.depends.toSet()
        for (repo in listOf("packages", "x11-packages", "root-packages")) {
            val folders = File(dir, repo).listFiles() ?: continue
            for (f in folders) {
                val file = File(f, "build.sh")
                if (!file.isFile || file.length() > 4000) continue
                val text = runCatching { file.readText() }.getOrNull() ?: continue
                if (!marker(facts.buildSystem, text)) continue
                val theirs = DEPENDS.find(text)?.groupValues?.get(1)?.split(',')?.map { it.trim().substringBefore(' ') }?.toSet() ?: emptySet()
                val score = 3.0 * (theirs intersect deps).size - 0.5 * (theirs - deps).size - text.lines().size / 15.0
                if (score > bestScore) { bestScore = score; best = f.name to text }
            }
        }
        return best
    }
}

/**
 * Checks a termux-packages build.sh against what the real recipes use. It only reads the text (never
 * runs it), so it's safe to apply to anything a model writes.
 */
object TermuxLint {
    class Lists(
        val packages: Set<String>, val variables: Set<String>, val steps: Set<String>, val licenses: Set<String>,
        /** termux_* functions the build system (scripts/build) defines */
        val functions: Set<String> = emptySet(),
    )

    private val REQUIRED = listOf("HOMEPAGE", "DESCRIPTION", "LICENSE", "MAINTAINER", "VERSION", "SRCURL", "SHA256")
    /** names models invent, and what Termux really calls them */
    private val MIXUPS = mapOf(
        "TERMUX_PKG_CONFIGURE_OPTS" to "TERMUX_PKG_EXTRA_CONFIGURE_ARGS",
        "TERMUX_PKG_CONFIGURE_ARGS" to "TERMUX_PKG_EXTRA_CONFIGURE_ARGS",
        "TERMUX_PKG_CONFIGURE_FLAGS" to "TERMUX_PKG_EXTRA_CONFIGURE_ARGS",
        "TERMUX_PKG_CMAKE_ARGS" to "TERMUX_PKG_EXTRA_CONFIGURE_ARGS (it is passed to cmake too)",
        "TERMUX_PKG_MAKE_ARGS" to "TERMUX_PKG_EXTRA_MAKE_ARGS",
        "TERMUX_PKG_URL" to "TERMUX_PKG_SRCURL",
        "TERMUX_PKG_SOURCE" to "TERMUX_PKG_SRCURL",
        "TERMUX_PKG_CHECKSUM" to "TERMUX_PKG_SHA256",
        "TERMUX_PKG_NAME" to "nothing: the package name is the folder name",
        "TERMUX_PKG_BUILD_DEPS" to "TERMUX_PKG_BUILD_DEPENDS",
    )
    /** build-phase function names from other build systems (PKGBUILD, ebuild, …) that Termux never calls */
    private val PHASE_NAMES = setOf("build", "configure", "install", "prepare", "package", "make", "check", "compile",
        "src_configure", "src_compile", "src_install", "src_prepare", "fetch", "download", "extract", "patch", "main")
    private val DEP_VARS = listOf("TERMUX_PKG_DEPENDS", "TERMUX_PKG_BUILD_DEPENDS", "TERMUX_PKG_RECOMMENDS", "TERMUX_PKG_SUGGESTS")
    private val ASSIGN = Regex("""^[ \t]*(?:export[ \t]+)?(TERMUX_PKG_[A-Z0-9_]+)\+?=(?:"((?:[^"\\]++|\\.)*+)"|'([^']*)'|([^\s#]*))""", setOf(RegexOption.MULTILINE))
    private val FUNC = Regex("""^[ \t]*(?:function[ \t]+)?([A-Za-z_][A-Za-z0-9_]*)[ \t]*\(\)[ \t]*\{?""", RegexOption.MULTILINE)

    /** Top-level TERMUX_PKG_* assignments (the first one of each name) and every name assigned anywhere. */
    fun values(text: String): Pair<Map<String, String>, List<String>> {
        val first = LinkedHashMap<String, String>()
        val names = mutableListOf<String>()
        ASSIGN.findAll(text).forEach { m ->
            val name = m.groupValues[1]
            names += name
            val v = m.groups[2]?.value ?: m.groups[3]?.value ?: m.groups[4]?.value ?: ""
            if (!v.startsWith("(")) first.putIfAbsent(name, v) // arrays (several sources) aren't checked
            else first.putIfAbsent(name, "\u0000array")
        }
        return first to names
    }

    private fun distance(a: String, b: String): Int {
        val prev = IntArray(b.length + 1) { it }
        val cur = IntArray(b.length + 1)
        for (i in 1..a.length) {
            cur[0] = i
            for (j in 1..b.length) cur[j] = minOf(cur[j - 1] + 1, prev[j] + 1, prev[j - 1] + if (a[i - 1] == b[j - 1]) 0 else 1)
            cur.copyInto(prev)
        }
        return prev[b.length]
    }

    /** Up to [n] names from [known] closest to [name] (for "did you mean"). */
    fun closest(name: String, known: Set<String>, n: Int = 3): List<String> {
        val base = name.removePrefix("lib")
        return known.asSequence()
            .map { it to if (it.startsWith(name) && name.length >= 6) 0 else minOf(distance(name, it), distance(base, it.removePrefix("lib"))) }
            .filter { it.second <= maxOf(2, name.length / 3) }
            .sortedBy { it.second }.take(n).map { it.first }.toList()
    }

    private fun suggest(name: String, known: Set<String>): String =
        closest(name, known).takeIf { it.isNotEmpty() }?.let { " Did you mean: ${it.joinToString(", ")}?" } ?: ""

    /** A checksum a model invented: real SHA-256 digests use most of the 16 hex digits and don't repeat runs. */
    fun looksMadeUp(sha: String): Boolean =
        sha.startsWith("e3b0c44298fc1c14") || // the checksum of an empty file, which models remember
            sha.toSet().size < 10 || Regex("(.{1,4})\\1{5,}").containsMatchIn(sha) ||
            (1..32).any { p -> sha.indices.all { sha[it] == sha[it % p] } } || "0123456789" in sha || "abcdef0123" in sha

    /** The licenses termux-packages' scripts/lint-packages.sh accepts (check_package_license). */
    val OFFICIAL_LICENSES = setOf(
        "AFL-2.1", "AFL-3.0", "APL-1.0", "APSL-2.0", "Apache-1.0", "Apache-1.1", "Apache-2.0", "Artistic-License-2.0", "Attribution",
        "BSD", "BSD 2-Clause", "BSD 3-Clause", "BSD New", "BSD Simplified", "BSL-1.0", "Bouncy-Castle", "CA-TOSL-1.1", "CC0-1.0",
        "CDDL-1.0", "CDDL-1.1", "CPAL-1.0", "CPL-1.0", "CPOL", "CPOL-1.02", "CUAOFFICE-1.0", "CeCILL-1", "CeCILL-2", "CeCILL-2.1",
        "CeCILL-B", "CeCILL-C", "Codehaus", "Copyfree", "curl", "Day", "Day-Addendum", "ECL2", "EPL-1.0", "EPL-2.0", "EUDATAGRID",
        "EUPL-1.1", "EUPL-1.2", "Eiffel-2.0", "Entessa-1.0", "Facebook-Platform", "Fair", "Frameworx-1.0",
        "GPL-2.0", "GPL-2.0-only", "GPL-2.0-or-later", "AGPL-3.0", "AGPL-3.0-only", "AGPL-3.0-or-later",
        "GPL-3.0", "GPL-3.0-only", "GPL-3.0-or-later", "Go", "hdparm", "HPND", "HSQLDB", "Historical", "IBMPL-1.0", "IJG", "IPAFont-1.0",
        "ISC", "IU-Extreme-1.1.1", "ImageMagick", "JA-SIG", "JSON", "JTidy", "LGPL-2.0", "LGPL-2.0-only", "LGPL-2.0-or-later",
        "LGPL-2.1", "LGPL-2.1-only", "LGPL-2.1-or-later", "LGPL-3.0", "LGPL-3.0-only", "LGPL-3.0-or-later",
        "LPPL-1.0", "Libpng", "Lucent-1.02", "MIT", "MPL-2.0", "MS-PL", "MS-RL", "MirOS", "Motosoto-0.9.1", "Mozilla-1.1", "Multics",
        "NASA-1.3", "NAUMEN", "NCSA", "NOSL-3.0", "NTP", "NUnit-2.6.3", "NUnit-Test-Adapter-2.6.3", "Nethack", "Nokia-1.0a",
        "OCLC-2.0", "OSL-3.0", "OpenLDAP", "OpenSSL", "OFL-1.1", "Opengroup", "PHP-3.0", "PHP-3.01", "PostgreSQL",
        "Public Domain", "Public Domain - SUN", "PythonPL", "PythonSoftFoundation", "QTPL-1.0", "RPL-1.5", "Real-1.0", "RicohPL",
        "SUNPublic-1.0", "Scala", "SimPL-2.0", "Sleepycat", "Sybase-1.0", "TMate", "UPL-1.0", "Unicode-DFS-2015", "Unlicense",
        "UoI-NCSA", "VIM License", "VovidaPL-1.0", "W3C", "WTFPL", "wxWindows", "X11", "Xnet", "ZLIB", "ZPL-2.0",
    )

    private val HEREDOC = Regex("""[^(/%#]<<-?\s*['"]?([A-Za-z0-9_]+)['"]?""")

    /**
     * The whitespace rules of lint-packages.sh: tabs for indentation (spaces only to align arrays),
     * no trailing whitespace, one newline at the end. Heredocs are left alone.
     */
    fun lintWhitespace(text: String): List<String> {
        val out = mutableListOf<String>()
        val spaces = mutableListOf<Int>(); val mixed = mutableListOf<Int>(); val trailing = mutableListOf<Int>()
        var heredoc: String? = null
        var inArray = false
        text.removeSuffix("\n").lines().forEachIndexed { i, line ->
            if (heredoc != null) { if (line.trim() == heredoc) heredoc = null; return@forEachIndexed }
            if ("<<<" !in line) HEREDOC.find(line)?.let { heredoc = it.groupValues[1] }
            if (Regex("""^(\t+ +| +\t+)""").containsMatchIn(line)) mixed += i + 1
            if ("=(" in line) inArray = true
            if (!inArray && line.startsWith(" ") && line.isNotBlank()) spaces += i + 1
            if (line.endsWith(")")) inArray = false
            if (line.endsWith(" ") || line.endsWith("\t")) trailing += i + 1
        }
        fun at(l: List<Int>) = l.take(5).joinToString(", ") + if (l.size > 5) ", …" else ""
        if (spaces.isNotEmpty()) out += "warning: use tabs for indentation, not spaces (lines ${at(spaces)})."
        if (mixed.isNotEmpty()) out += "warning: mixed tabs and spaces in the indentation (lines ${at(mixed)})."
        if (trailing.isNotEmpty()) out += "warning: trailing whitespace (lines ${at(trailing)})."
        if (text.isNotEmpty() && !text.endsWith("\n")) out += "warning: the file must end with a newline."
        if (text.endsWith("\n\n")) out += "warning: blank lines at the end of the file."
        return out
    }

    /**
     * Fixes what lint-packages.sh would reject only for whitespace, so the model's fix rounds go to
     * real problems: leading spaces become tabs (4 or 2 per level, outside heredocs and arrays),
     * trailing whitespace goes, and the file ends with one newline.
     */
    fun formatWhitespace(text: String): String {
        val lines = text.replace("\r\n", "\n").trimEnd('\n', ' ', '\t').lines()
        val indents = lines.map { l -> l.takeWhile { it == ' ' }.length }.filter { it > 0 }
        val unit = if (indents.isNotEmpty() && indents.all { it % 4 == 0 }) 4 else 2
        var heredoc: String? = null
        var inArray = false
        val out = lines.map { line ->
            if (heredoc != null) { if (line.trim() == heredoc) heredoc = null; return@map line }
            var l = line.trimEnd(' ', '\t')
            if ("<<<" !in l) HEREDOC.find(l)?.let { heredoc = it.groupValues[1] }
            if ("=(" in l) inArray = true
            if (!inArray && l.startsWith(" ")) {
                val n = l.takeWhile { it == ' ' }.length
                l = "\t".repeat((n + unit - 1) / unit) + l.drop(n)
            }
            if (l.endsWith(")")) inArray = false
            l
        }
        return out.joinToString("\n") + "\n"
    }

    private val CALL = Regex("""(?<![\w${'$'}{./-])(termux_[a-z0-9_]+)(?=\s|;|$|\))""", RegexOption.MULTILINE)
    private val TOOLCHAINS = listOf(
        Regex("""(^|[\s;&|(])go (build|install|mod|get)\b""") to "termux_setup_golang",
        Regex("""(^|[\s;&|(])cargo (build|install)\b""") to "termux_setup_rust",
        Regex("""(^|[\s;&|(])meson (setup|compile)?\b""") to "termux_setup_meson",
        Regex("""(^|[\s;&|(])zig build\b""") to "termux_setup_zig",
    )

    /** Build-system functions the recipe calls: they must exist, and toolchains need their termux_setup_*. */
    private fun lintCalls(text: String, lists: Lists): List<String> {
        if (lists.functions.isEmpty()) return emptyList()
        val out = mutableListOf<String>()
        val defined = functions(text).keys
        val code = text.lines().filter { !it.trim().startsWith("#") }.joinToString("\n")
        CALL.findAll(code).map { it.groupValues[1] }.distinct().forEach { f ->
            if (f in lists.functions || f in defined || f in lists.steps) return@forEach
            out += "error: $f isn't a function of the Termux build system.${suggest(f, lists.functions)} " +
                "(termux_script lists them; termux_script NAME shows one.)"
        }
        for ((use, setup) in TOOLCHAINS) {
            if (use.containsMatchIn(code) && setup !in code) {
                out += "error: the recipe runs ${use.find(code)!!.value.trim()} but never calls $setup, which installs and " +
                    "sets up that toolchain for cross-compiling; call it first in the step that builds."
            }
        }
        return out
    }

    private val PROJECT_URL = Regex("""https?://(?:www\.)?(github\.com|gitlab\.com|codeberg\.org|git\.sr\.ht|bitbucket\.org)/([^/\s)]+/[^/\s)#?]+)""")
    private val VERSION_WORD = Regex("""(?<![\w.])v?(\d+(?:\.\d+){1,3}[a-z]?)(?![\w.])""")

    /**
     * Checks the recipe against what the user asked for ([request], their message): the project URL
     * they gave and the version they named. Small models tend to replace both with made-up ones.
     */
    fun lintRequest(text: String, request: String): List<String> {
        if (request.isBlank()) return emptyList()
        val out = mutableListOf<String>()
        val (v, _) = values(text)
        val urls = listOfNotNull(v["TERMUX_PKG_HOMEPAGE"], v["TERMUX_PKG_SRCURL"]).joinToString(" ").lowercase()
        for (m in PROJECT_URL.findAll(request)) {
            val repo = m.groupValues[2].removeSuffix(".git").lowercase()
            if (repo !in urls) {
                out += "error: the request names the project ${m.value.removeSuffix(".git")}, but TERMUX_PKG_HOMEPAGE and " +
                    "TERMUX_PKG_SRCURL don't point there. Use that project's URLs."
            }
        }
        val asked = VERSION_WORD.findAll(PROJECT_URL.replace(request, " ")).map { it.groupValues[1] }.toSet()
        val ver = v["TERMUX_PKG_VERSION"]?.substringAfter(':')
        if (asked.size == 1 && ver != null && '$' !in ver && ver != asked.first()) {
            out += "error: the request is for version ${asked.first()}, but TERMUX_PKG_VERSION is \"$ver\"."
        }
        return out
    }

    private fun setValue(text: String, name: String, value: String): String {
        val line = Regex("""(?m)^[ \t]*(?:export[ \t]+)?$name=(?:"(?:[^"\\]++|\\.)*+"|'[^']*'|[^\s#]*)[^\n]*$""")
        val quoted = if (Regex("""^[0-9a-f]{64}$""").matches(value) || value == "true" || value == "false") value else "\"$value\""
        return if (line.containsMatchIn(text)) line.replaceFirst(text, Regex.escapeReplacement("$name=$quoted"))
        else {
            // after the last TERMUX_PKG_ line at the top
            val lines = text.lines().toMutableList()
            val at = lines.indexOfLast { it.startsWith("TERMUX_PKG_") }.let { if (it < 0) 0 else it + 1 }
            lines.add(at, "$name=$quoted")
            lines.joinToString("\n")
        }
    }

    /**
     * Mechanical fixes the app makes itself, so the model's fix rounds go to real problems: values the
     * scan of an uploaded source knows for sure ([facts]), and conventions with one right answer.
     * Returns the fixed text and what was changed.
     */
    fun autofix(text0: String, facts0: ProjectFacts?): Pair<String, List<String>> {
        var text = text0
        // the facts are for one project: a recipe for something else keeps its own values
        val facts = facts0?.takeIf { aboutProject(text0, it) }
        val done = mutableListOf<String>()
        if (text.startsWith("#!")) { text = text.substringAfter('\n'); done += "removed the #! line" }
        if (Regex("""(?m)^export[ \t]+TERMUX_PKG_""").containsMatchIn(text)) {
            text = text.replace(Regex("""(?m)^export[ \t]+(TERMUX_PKG_)"""), "$1"); done += "removed export from TERMUX_PKG_ lines"
        }
        if (Regex("""(?m)^set\s+-[a-z]*e[a-z]*\s*$""").containsMatchIn(text)) {
            text = text.replace(Regex("""(?m)^set\s+-[a-z]*e[a-z]*\s*\n"""), ""); done += "removed set -e"
        }
        // configure / make / make install written at the top level: the default steps, run by the build system
        run {
            val kept = StringBuilder()
            var removed = 0
            val lines = text.split('\n')
            val inside = insideFunctions(lines)
            // the uploaded project's own build tool run by hand at the top level (cmake …, meson setup …, ninja)
            val ownTool = when {
                facts?.buildSystem?.startsWith("cmake") == true -> Regex("""^(cmake|ninja|make)(\s|$)""")
                facts?.buildSystem == "meson" -> Regex("""^(meson|ninja)(\s|$)""")
                else -> null
            }
            var i = 0
            while (i < lines.size) {
                // a command continued with \ over several lines is one block
                var end = i
                while (end < lines.size - 1 && lines[end].trimEnd().endsWith("\\")) end++
                val line = lines[i]
                val top = !inside[i] && line == line.trimStart() && line.isNotBlank()
                if (top && (DEFAULT_STEP_LINE.matches(line.trim() + "\n") || ownTool?.containsMatchIn(line) == true)) removed++
                else for (k in i..end) kept.append(lines[k]).append('\n')
                i = end + 1
            }
            if (removed > 0) { text = kept.toString().removeSuffix("\n"); done += "removed $removed top-level build command(s): the build system runs configure, make and make install itself" }
        }
        // the build tools termux_setup_* brings are not package dependencies
        for ((tool, setup) in listOf("golang" to "termux_setup_golang", "rust" to "termux_setup_rust", "zig" to "termux_setup_zig", "ninja" to "termux_setup_ninja")) {
            if (setup !in text) continue
            // (a runtime dependency can be real: delve and tinygo run go; lintFacts asks about it instead)
            for (dv in listOf("TERMUX_PKG_BUILD_DEPENDS")) {
                val cur = values(text).first[dv] ?: continue
                if (cur.startsWith("\u0000") || cur.startsWith("(")) continue
                val items = cur.split(',').map { it.trim() }.filter { it.isNotEmpty() }
                val rest = items.filter { it.substringBefore(' ') != tool }
                if (rest.size == items.size) continue
                text = if (rest.isEmpty()) text.replace(Regex("""(?m)^$dv=(?:"[^"]*"|\S*)[ \t]*\n?"""), "") else setValue(text, dv, rest.joinToString(", "))
                done += "removed $tool from $dv: $setup provides it for the build"
            }
        }
        // values written as arrays or computed are left as they are
        val v = values(text).first.filterValues { !it.startsWith("(") && !it.startsWith("\u0000") }
        // placeholders only: a real name stays (the linter still asks for an @)
        v["TERMUX_PKG_MAINTAINER"]?.let { if ('@' !in it && '<' !in it &&
            Regex("""^\s*$|your|name|example|maintainer|unknown|^termux$|^me$|^user$|todo""", RegexOption.IGNORE_CASE).containsMatchIn(it)) { text = setValue(text, "TERMUX_PKG_MAINTAINER", "@termux"); done += "TERMUX_PKG_MAINTAINER=\"@termux\"" } }
        v["TERMUX_PKG_EXTRA_CONFIGURE_ARGS"]?.let { args ->
            // only the default prefix: a recipe may install somewhere else on purpose ($TERMUX_PREFIX/opt/…)
            val prefix = """(?:"?\$\{?(?:TERMUX_)?PREFIX\}?"?|/data/data/com\.termux/files/usr)/?(?=\s|$)"""
            val cleaned = args.replace(Regex("""(^|\s)--prefix=$prefix"""), "").replace(Regex("""(^|\s)-DCMAKE_INSTALL_PREFIX=$prefix"""), "")
            if (cleaned != args) {
                text = if (cleaned.isBlank()) text.replace(Regex("""(?m)^TERMUX_PKG_EXTRA_CONFIGURE_ARGS=(?:"(?:[^"\\]++|\\.)*+"|\S*)\n?"""), "")
                else setValue(text, "TERMUX_PKG_EXTRA_CONFIGURE_ARGS", cleaned.trim())
                done += "removed --prefix (the build system sets it)"
            }
        }
        val ver = values(text).first["TERMUX_PKG_VERSION"]?.takeIf { !it.startsWith("(") && !it.startsWith("\u0000") }
        values(text).first["TERMUX_PKG_SRCURL"]?.takeIf { !it.startsWith("(") && !it.startsWith("\u0000") }?.let { url ->
            if (!ver.isNullOrEmpty() && ver.length >= 3 && '$' !in ver && ver in url && "TERMUX_PKG_VERSION" !in url) {
                text = setValue(text, "TERMUX_PKG_SRCURL", url.replace(ver, "\${TERMUX_PKG_VERSION}")); done += "SRCURL uses \${TERMUX_PKG_VERSION}"
            }
        }
        if (facts != null) {
            val cur = values(text).first
            fun fix(name: String, value: String?, label: String) {
                if (value.isNullOrEmpty() || cur[name] == value) return
                text = setValue(text, name, value); done += "$label from the uploaded source: $name=$value"
            }
            fix("TERMUX_PKG_SHA256", facts.sha256, "checksum")
            fix("TERMUX_PKG_VERSION", facts.version, "version")
            if (facts.licenses.isNotEmpty() && cur["TERMUX_PKG_LICENSE"]?.split(',')?.map { it.trim() }?.toSet() != facts.licenses.toSet()) {
                fix("TERMUX_PKG_LICENSE", facts.licenses.joinToString(", "), "license")
            }
            fix("TERMUX_PKG_SRCURL", facts.srcUrl, "download URL")
            // what the model left out of the app's draft (only values the scan knows, not TODOs)
            val draft = values(facts.draftRecipe()).first
            val now = values(text).first
            for ((name, value) in draft) {
                if (name in now || value.startsWith("\u0000")) continue
                if ("TODO" in value && name.removePrefix("TERMUX_PKG_") !in REQUIRED) continue
                if (name == "TERMUX_PKG_EXTRA_CONFIGURE_ARGS" && "termux_step_configure()" in text) continue
                text = setValue(text, name, value.trim('\n')); done += "added $name from the app's draft"
            }
            // build steps of the draft the model dropped (KDE host tooling, cargo/go build, autoreconf…)
            val mine = functions(text).keys
            for ((fn, block) in functionBlocks(facts.draftRecipe())) {
                if (fn in mine) continue
                // the model's own step that does the same job keeps its version
                if (fn == "termux_step_pre_configure" && "termux_step_configure" in mine) continue
                text = text.trimEnd('\n') + "\n\n" + block + "\n"; done += "added $fn() from the app's draft"
            }
            // dependencies the scan found must be listed
            if (facts.depends.isNotEmpty()) {
                val have = cur["TERMUX_PKG_DEPENDS"]?.split(',')?.map { it.trim().substringBefore(' ') }?.filter { it.isNotEmpty() } ?: emptyList()
                val missing = facts.depends.filter { it !in have }
                if (missing.isNotEmpty() && cur["TERMUX_PKG_DEPENDS"]?.startsWith("\u0000") != true) {
                    text = setValue(text, "TERMUX_PKG_DEPENDS", (have + missing).distinct().joinToString(", "))
                    done += "added dependencies the source needs: ${missing.joinToString(", ")}"
                }
            }
        }
        orderHeader(text)?.let { text = it }
        return formatWhitespace(text) to done
    }

    private val ORDER = listOf("HOMEPAGE", "DESCRIPTION", "LICENSE", "LICENSE_FILE", "MAINTAINER", "VERSION", "REVISION", "SRCURL", "SHA256")

    /** The usual order for the first lines (HOMEPAGE, DESCRIPTION, … SHA256 first), when they are one-line assignments. */
    private fun orderHeader(text: String): String? {
        val lines = text.split('\n')
        val simple = Regex("""^TERMUX_PKG_([A-Z0-9_]+)=(?:"[^"\n]*"|'[^'\n]*'|[^\s"'(]*)\s*$""")
        val n = lines.indexOfFirst { !simple.matches(it) }.let { if (it < 0) lines.size else it }
        // only a jumbled header (HOMEPAGE not first); real recipes have their own reasons for small variations
        if (n < 2 || lines[0].startsWith("TERMUX_PKG_HOMEPAGE=")) return null
        val head = lines.subList(0, n)
        val sorted = head.withIndex().sortedWith(compareBy({ ORDER.indexOf(simple.find(it.value)!!.groupValues[1]).let { i -> if (i < 0) ORDER.size else i } }, { it.index })).map { it.value }
        return if (sorted == head) null else (sorted + lines.subList(n, lines.size)).joinToString("\n")
    }

    /** For each line: is it inside a function ("name() {" up to the "}" that starts a line)? */
    private fun insideFunctions(lines: List<String>): BooleanArray {
        val out = BooleanArray(lines.size)
        var inFn = false
        for ((i, l) in lines.withIndex()) {
            if (!inFn && Regex("""^(?:function[ \t]+)?[A-Za-z_][A-Za-z0-9_]*[ \t]*\(\)[ \t]*\{?[ \t]*$""").matches(l)) { inFn = true; out[i] = true; continue }
            out[i] = inFn
            if (inFn && l.startsWith("}")) inFn = false
        }
        return out
    }

    /**
     * Checks that need the scan of the uploaded source: steps the project's build system makes
     * unnecessary, and options that turn on libraries the recipe doesn't depend on.
     */
    fun lintFacts(text: String, facts: ProjectFacts?): List<String> {
        if (facts == null || !aboutProject(text, facts)) return emptyList()
        val out = mutableListOf<String>()
        val bs = facts.buildSystem
        if ((bs.startsWith("autotools") || bs.startsWith("cmake") || bs == "meson") && "termux_step_configure" in functions(text)) {
            val tool = when { bs.startsWith("cmake") -> "cmake"; bs == "meson" -> "meson"; else -> "./configure" }
            out += "warning: this is a${if (bs == "autotools" || bs == "autotools-no-configure") "n autotools" else " " + bs.substringBefore('+')} project, so the build " +
                "system runs $tool itself with the cross-compile options; a termux_step_configure() of your own loses them. Remove it " +
                "and put options in TERMUX_PKG_EXTRA_CONFIGURE_ARGS."
        }
        if (bs == "autotools" && functions(text).values.flatten().any { Regex("""(^|\s)(\./autogen\.sh|autoreconf)\b""").containsMatchIn(it) }) {
            out += "warning: the uploaded source already has a ./configure script (it's a release tarball): running ./autogen.sh or " +
                "autoreconf isn't needed and needs autoconf/automake in TERMUX_PKG_BUILD_DEPENDS. Remove it."
        }
        val v = values(text).first
        val runtime = v["TERMUX_PKG_DEPENDS"].orEmpty().split(',').map { it.trim().substringBefore(' ') }
        for ((tool, setup) in listOf("golang" to "termux_setup_golang", "rust" to "termux_setup_rust")) {
            if (tool in runtime && setup in text) out += "warning: $tool in TERMUX_PKG_DEPENDS makes every user install it, but $setup already " +
                "provides it for the build. Keep it only if the program runs $tool itself when it's used; otherwise remove it."
        }
        val deps = listOfNotNull(v["TERMUX_PKG_DEPENDS"], v["TERMUX_PKG_BUILD_DEPENDS"]).flatMap { it.split(',') }.map { it.trim().substringBefore(' ') }.toSet()
        val lower = text.lowercase()
        for (o in facts.optional) {
            val upstream = o.substringBefore(" →").trim().lowercase()
            val pkg = o.substringAfter("→ ", "").trim().ifEmpty { null }
            if (pkg != null && pkg in deps) continue
            val keys = setOfNotNull(upstream, upstream.removePrefix("lib"), pkg?.removePrefix("lib")).filter { it.length >= 3 }
            val opt = keys.firstNotNullOfOrNull { k -> Regex("""--(enable|with)-${Regex.escape(k)}\b(?!=no)""").find(lower)?.value } ?: continue
            out += if (pkg != null) "warning: $opt turns on $upstream, which the source only uses as an option: add $pkg to TERMUX_PKG_DEPENDS, or leave the option out."
            else "warning: $opt needs $upstream, which isn't packaged in Termux: leave the option out."
        }
        // the source's whole option list pasted in: those are choices, not what Termux needs
        val known = facts.options.map { it.trim().substringBefore('=').substringBefore(' ') }.filter { it.startsWith("--") || it.startsWith("-D") }.toSet()
        val given = Regex("""(--(?:enable|with)-[\w-]+|-D[A-Za-z0-9_]+)""").findAll(v["TERMUX_PKG_EXTRA_CONFIGURE_ARGS"].orEmpty() + "\n" +
            functions(text).values.flatten().filter { "configure" in it || "cmake" in it || "meson" in it }.joinToString("\n")).map { it.value }.toSet()
        val copied = given intersect known
        if (copied.size >= 4) {
            out += "warning: the recipe turns on ${copied.size} of the options the source offers (${copied.take(5).joinToString(" ")}…). The defaults are " +
                "what Termux builds; keep only options the package needs (each extra feature may need another library)."
        }
        return out
    }

    /** The app's draft for [facts], when [mine] (the model's recipe for that project) has errors and the draft has none. */
    fun betterDraft(mine: String, facts: ProjectFacts, lists: Lists): String? {
        fun errors(text: String) = (lint(text, lists) + lintFacts(text, facts)).filter { it.startsWith("error") }
        if (!aboutProject(mine, facts) || errors(mine).isEmpty()) return null
        return formatWhitespace(facts.draftRecipe()).takeIf { errors(it).isEmpty() }
    }

    /** Is [text] a recipe for the project [facts] describes? (Facts from an upload apply only to that.) */
    fun aboutProject(text: String, facts: ProjectFacts): Boolean {
        val v = values(text).first
        val about = listOfNotNull(v["TERMUX_PKG_SRCURL"], v["TERMUX_PKG_HOMEPAGE"]).filter { it != "TODO" }.joinToString(" ")
        return about.isEmpty() || about.contains(facts.name, ignoreCase = true) || (facts.homepage != null && about.contains(facts.homepage))
    }

    /** Each function's full text ("name() {" … "}"), by name. */
    private fun functionBlocks(text: String): Map<String, String> {
        val out = LinkedHashMap<String, String>()
        val lines = text.lines()
        var i = 0
        while (i < lines.size) {
            val m = Regex("""^(?:function[ \t]+)?([A-Za-z_][A-Za-z0-9_]*)[ \t]*\(\)[ \t]*\{?[ \t]*$""").find(lines[i])
            if (m == null) { i++; continue }
            val start = i
            i++
            while (i < lines.size && !lines[i].startsWith("}")) i++
            out.putIfAbsent(m.groupValues[1], lines.subList(start, minOf(i + 1, lines.size)).joinToString("\n"))
            i++
        }
        return out
    }

    /** Bodies of the shell functions in a recipe (from "name() {" to the "}" that starts a line). */
    fun functions(text: String): Map<String, List<String>> {
        val out = LinkedHashMap<String, List<String>>()
        val lines = text.lines()
        var i = 0
        while (i < lines.size) {
            val m = Regex("""^(?:function[ \t]+)?([A-Za-z_][A-Za-z0-9_]*)[ \t]*\(\)[ \t]*\{?[ \t]*$""").find(lines[i])
            if (m == null) { i++; continue }
            val body = mutableListOf<String>()
            i++
            while (i < lines.size && !lines[i].startsWith("}")) { body += lines[i]; i++ }
            out.putIfAbsent(m.groupValues[1], body.map { it.trim() }.filter { it.isNotEmpty() && it != "{" && !it.startsWith("#") })
            i++
        }
        return out
    }

    private val TOP_LEVEL_COMMAND = Regex("""^(cd|make|\./configure|\./autogen\.sh|autoreconf|cmake|ninja|meson|cargo|go|gcc|cc|clang|g\+\+|install|cp|mv|rm|mkdir|tar|unzip|wget|curl|git|python3?|pip3?|npm|sh|bash)(\s|$)""")
    /** the default steps written out at the top level: what the build system does anyway */
    private val DEFAULT_STEP_LINE = Regex("""(?m)^(cd\s+\S+(\s*\|\|\s*(exit|return)( \d+)?)?|\./configure(\s+--prefix=\S+)?|make(\s+(-j\s*\S+|V=1|\$\{?TERMUX_PKG_EXTRA_MAKE_ARGS\}?|"\$\{?TERMUX_PKG_EXTRA_MAKE_ARGS\}?"))*(\s+install)?(\s+(\$\{?TERMUX_PKG_EXTRA_MAKE_ARGS\}?|"\$\{?TERMUX_PKG_EXTRA_MAKE_ARGS\}?"))?)[ \t]*\n""")

    private val CONFIGURE_CALL = Regex("""(^|[;&|\s])(\./configure|\$\{?TERMUX_PKG_SRCDIR\}?/configure)\b""")
    private val FOREIGN_VARS = Regex("""\$\{?(PKG_PREFIX|pkgdir|DESTDIR|PKGDIR)\b""")
    private val PREFIX_VAR = Regex("""\$\{?PREFIX\b""")

    /** What the build steps do wrong: things the build system already does, and other systems' variables. */
    private fun lintSteps(text: String, values: Map<String, String>): List<String> {
        val out = mutableListOf<String>()
        val fns = functions(text)
        for ((name, body) in fns) {
            if (!name.startsWith("termux_step_")) continue
            if (name in setOf("termux_step_pre_configure", "termux_step_post_configure", "termux_step_make", "termux_step_make_install") &&
                body.any { CONFIGURE_CALL.containsMatchIn(it) }) {
                out += "warning: $name() runs ./configure, but the build system runs it itself (after termux_step_pre_configure, " +
                    "with --prefix=\$TERMUX_PREFIX and the cross-compile options). Put configure options in " +
                    "TERMUX_PKG_EXTRA_CONFIGURE_ARGS instead. If the source has no configure script yet, run ./autogen.sh " +
                    "(or autoreconf -fi) in termux_step_pre_configure."
            }
            if (name in setOf("termux_step_pre_configure", "termux_step_configure", "termux_step_make") &&
                body.any { Regex("""(^|[\s;&|])(tar\s+-?[a-zA-Z]*x|unzip\s|wget\s|curl\s.*-[a-zA-Z]*O|git\s+clone)""").containsMatchIn(it) &&
                    ("TERMUX_PKG_VERSION" in it || "TERMUX_PKG_SRCURL" in it) }) {
                out += "warning: $name() downloads or unpacks the source itself, but the build system already downloads " +
                    "TERMUX_PKG_SRCURL, checks TERMUX_PKG_SHA256 and unpacks it, and the steps run inside the unpacked source."
            }
            if (name == "termux_step_make" && body.all { it == ":" || it == "true" }) {
                out += "note: termux_step_make() is empty, so nothing gets compiled. That's only right for packages with " +
                    "nothing to build (scripts, data); otherwise remove it and let the build system run make/cmake/ninja."
            }
            if (name == "termux_step_make" && body.isNotEmpty() && body.all { Regex("""^make( +-j *\S+)?$""").matches(it) }) {
                out += "warning: termux_step_make() only runs make, which the build system already does (with the right -j); remove it."
            }
            if (name == "termux_step_make_install" && body.isNotEmpty() && body.all { it.startsWith("make install") }) {
                out += "warning: termux_step_make_install() only runs make install, which the build system already does " +
                    "(into \$TERMUX_PREFIX); remove it."
            }
        }
        for ((name, body) in fns) {
            if (name != "termux_step_make_install") continue // an empty make/configure is how recipes skip a step
            if (body.all { it == ":" || it == "true" || it == "return" || it == "return 0" }) {
                out += if (name == "termux_step_make_install") {
                    "error: termux_step_make_install() is empty, so nothing gets installed. Remove it (the default runs make install) " +
                        "or install the files into \$TERMUX_PREFIX."
                } else "warning: $name() is empty, which skips that step. Remove it unless the step really must be skipped."
            }
        }
        // top level (outside functions): recipes only set variables
        val allLines = text.lines()
        val inside = insideFunctions(allLines)
        for ((i, raw) in allLines.withIndex()) {
            val l = raw.trim()
            if (!inside[i] && !l.startsWith("#")) {
                if (Regex("""^(\.|source)\s+\S""").containsMatchIn(l)) {
                    out += "error: \"$l\": recipes don't load other files; build-package.sh provides everything (termux_setup_*, " +
                        "\$TERMUX_PREFIX, \$CC, …)."
                }
                if (Regex("""^set\s+-[a-z]*e""").containsMatchIn(l)) out += "warning: remove \"$l\"; build-package.sh sets the shell options."
                if (TOP_LEVEL_COMMAND.containsMatchIn(l)) {
                    out += "error: \"$l\" is outside any termux_step_* function, so it runs when the build system reads the recipe " +
                        "(before the source is even downloaded). Put it in a step function, or remove it: configure, make and " +
                        "make install are the default steps."
                }
            }
        }
        val code = text.lines().map { it.trim() }.filter { !it.startsWith("#") && !it.startsWith("echo") }
        code.flatMap { l -> FOREIGN_VARS.findAll(l).map { it.groupValues[1] }.toList() }.distinct().forEach { v ->
            out += "error: \$$v isn't set in Termux builds (that's another build system's variable). Install into \$TERMUX_PREFIX; " +
                "the build system packages what lands there."
        }
        if (code.any { PREFIX_VAR.containsMatchIn(it) && Regex("""--prefix|install|cmake|meson""").containsMatchIn(it) }) {
            out += "error: use \$TERMUX_PREFIX (not \$PREFIX) in build steps; \$PREFIX only exists on the phone."
        }
        val url = values["TERMUX_PKG_SRCURL"] ?: ""
        val autotools = CONFIGURE_CALL.containsMatchIn(text)
        if (Regex("""github\.com/[^/]+/[^/]+/archive/""").containsMatchIn(url) && autotools &&
            !Regex("""autogen|autoreconf|bootstrap|termux_step_configure""").containsMatchIn(text)) {
            out += "warning: a GitHub /archive/ URL is a snapshot of the git tree, which usually has no ./configure script: " +
                "either run ./autogen.sh (or autoreconf -fi) in termux_step_pre_configure, or use the project's release " +
                "tarball (https://github.com/OWNER/REPO/releases/download/...), which includes it."
        }
        if (text.startsWith("#!")) out += "note: Termux recipes have no #! line (build-package.sh reads them); it can go."
        return out
    }

    /** Problems found, one per line ("error: …" must be fixed, "warning: …" should be). Empty = looks right. */
    fun lint(text: String, lists: Lists): List<String> {
        val out = mutableListOf<String>()
        val (all, names) = values(text)
        if (Regex("""^export[ \t]+TERMUX_PKG_""", RegexOption.MULTILINE).containsMatchIn(text)) {
            out += "warning: don't export TERMUX_PKG_* variables; write them as plain assignments (TERMUX_PKG_VERSION=1.0)."
        }
        if (names.isEmpty()) {
            return listOf("error: this is not a termux-packages recipe. A Termux build.sh only sets TERMUX_PKG_* variables " +
                "(TERMUX_PKG_HOMEPAGE, TERMUX_PKG_DESCRIPTION, TERMUX_PKG_LICENSE, TERMUX_PKG_MAINTAINER, TERMUX_PKG_VERSION, " +
                "TERMUX_PKG_SRCURL, TERMUX_PKG_SHA256, TERMUX_PKG_DEPENDS, …) and, only when needed, termux_step_* functions; " +
                "the build system does configure/make/install itself. Run `recipe NAME` with a similar package (for example " +
                "`recipe nano`) to see one.")
        }
        if ("TERMUX_PKG_DEPENDS" !in all && "TERMUX_PKG_VERSION" in all) {
            out += "note: no TERMUX_PKG_DEPENDS: if the program links to libraries (ncurses for terminal UIs, openssl, zlib, " +
                "libc++ for C++…), list them (search_recipes NAME shows the package names)."
        }
        val noSource = all["TERMUX_PKG_METAPACKAGE"] == "true" || all["TERMUX_PKG_SKIP_SRC_EXTRACT"] == "true"
        val gitSource = all["TERMUX_PKG_SRCURL"]?.startsWith("git+") == true
        for (k in REQUIRED) if ("TERMUX_PKG_$k" !in all) {
            if ((k == "SRCURL" || k == "SHA256") && noSource) continue
            if (k == "SHA256" && gitSource) continue
            out += "error: missing TERMUX_PKG_$k."
        }
        // values worked out by the script itself (arrays, ${'$'}{…}) aren't checked
        val v = all.filter { (k, x) -> x != "\u0000array" && ('$' !in x || k == "TERMUX_PKG_SRCURL" || k in DEP_VARS) }
        // TERMUX_PKG_ misspelled (TERUX_PKG_VERSION, TERMUX_PGK_…): the build system never sees it
        Regex("""(?m)^(?:export[ \t]+)?([A-Z][A-Z0-9]*_P[A-Z]{1,3}_[A-Z0-9_]+)=""").findAll(text).map { it.groupValues[1] }.distinct()
            .filter { !it.startsWith("TERMUX_PKG_") && !it.startsWith("TERMUX_PKGS_") }
            .forEach { n ->
                val prefix = n.substring(0, n.indexOf('_', n.indexOf('_') + 1) + 1)
                if (distance(prefix, "TERMUX_PKG_") <= 2) {
                    val fixed = "TERMUX_PKG_" + n.removePrefix(prefix)
                    out += "error: $n is misspelled, so the build system ignores it; it should be $fixed."
                }
            }
        for (n in names.distinct()) if (n !in lists.variables) {
            val hint = MIXUPS[n]?.let { " Use $it." } ?: suggest(n, lists.variables)
            out += "error: $n is not a variable Termux recipes use.$hint"
        }
        for (m in FUNC.findAll(text)) {
            val f = m.groupValues[1]
            if (f.startsWith("termux_step_")) {
                if (f !in lists.steps) out += "error: $f() is not a Termux build step.${suggest(f, lists.steps)}"
            } else if (f.lowercase().removePrefix("do_").removePrefix("pre_").removePrefix("post_") in PHASE_NAMES) {
                out += "warning: $f() isn't a Termux build step; recipes use termux_step_* functions " +
                    "(e.g. termux_step_pre_configure, termux_step_make, termux_step_post_make_install)."
            }
        }
        v["TERMUX_PKG_LICENSE"]?.let { lic ->
            val custom = "custom" in lic || lic == "non-free"
            for (l in lic.split(',').map { it.trim() }.filter { it.isNotEmpty() }) if (!custom && l !in OFFICIAL_LICENSES) {
                out += "error: license \"$l\" isn't used by any Termux package; use an SPDX name like GPL-2.0, GPL-3.0, MIT, " +
                    "Apache-2.0, BSD 3-Clause (check the project's COPYING / LICENSE file).${suggest(l, lists.licenses)}"
            }
        }
        for (dv in DEP_VARS) {
            val deps = v[dv] ?: continue
            for (alt in deps.split(',').flatMap { it.split('|') }) {
                val dep = alt.replace(Regex("""\(.*?\)"""), "").trim()
                if (dep.isEmpty() || '$' in dep || dep in lists.packages || dep.removeSuffix("-static") in lists.packages) continue
                val level = if (dv.endsWith("DEPENDS")) "error" else "warning"
                out += "$level: $dv: \"$dep\" is not a Termux package.${suggest(dep, lists.packages)}"
            }
        }
        v["TERMUX_PKG_VERSION"]?.let { ver ->
            if (ver.startsWith("v") || ver.startsWith("V")) out += "error: TERMUX_PKG_VERSION=\"$ver\": no \"v\" prefix (write the number, e.g. ${ver.drop(1)})."
            if (ver.any { it.isWhitespace() }) out += "error: TERMUX_PKG_VERSION contains spaces."
        }
        val ver = v["TERMUX_PKG_VERSION"]?.removePrefix("v")?.removePrefix("V")?.substringAfter(':')
        v["TERMUX_PKG_SRCURL"]?.let { url ->
            if (!ver.isNullOrEmpty() && ver.length >= 3 && ver in url && "TERMUX_PKG_VERSION" !in url) {
                out += "warning: TERMUX_PKG_SRCURL has the version written out; use \${TERMUX_PKG_VERSION} so updates only change one line."
            }
            if (url == "TODO") out += "note: TERMUX_PKG_SRCURL is TODO: it isn't in the source; ask the user for it rather than guessing."
            else if (!url.startsWith("https://") && !url.startsWith("http://") && !url.startsWith("git+")) out += "warning: TERMUX_PKG_SRCURL should be an https:// URL."
        }
        v["TERMUX_PKG_SHA256"]?.let { sha ->
            when {
                sha == "TODO" || sha.isEmpty() -> out += "note: TERMUX_PKG_SHA256 still needs the real checksum (sha256sum of the source tarball)."
                sha == "SKIP_CHECKSUM" -> {}
                !Regex("^[0-9a-f]{64}$").matches(sha) -> out += "error: TERMUX_PKG_SHA256 must be 64 hex digits (or TODO until you have it)."
                looksMadeUp(sha) -> out += "error: TERMUX_PKG_SHA256 looks made up (repeating digits). Write TODO: the real " +
                    "checksum comes from the downloaded source (sha256sum), it can't be guessed."
            }
        }
        v["TERMUX_PKG_DESCRIPTION"]?.let { if (it.length > 100) out += "note: TERMUX_PKG_DESCRIPTION is ${it.length} characters; keep it under 100." }
        v["TERMUX_PKG_REVISION"]?.let { r ->
            if (r.toLongOrNull()?.let { it in 1..999_999_999 } != true) out += "error: TERMUX_PKG_REVISION must be a number from 1 (or left out for the first build)."
        }
        for (b in listOf("BUILD_IN_SRC", "SKIP_SRC_EXTRACT", "METAPACKAGE", "ESSENTIAL", "NO_STATICSPLIT", "HAS_DEBUG",
            "PLATFORM_INDEPENDENT", "HOSTBUILD", "FORCE_CMAKE", "AUTO_UPDATE")) {
            v["TERMUX_PKG_$b"]?.let { if (it != "true" && it != "false") out += "error: TERMUX_PKG_$b must be true or false." }
        }
        out += lintWhitespace(text)
        v["TERMUX_PKG_MAINTAINER"]?.let {
            if ('@' !in it && "<" !in it) out += "warning: TERMUX_PKG_MAINTAINER is \"@termux\" for packages in termux-packages (or a GitHub @name)."
        }
        v["TERMUX_PKG_HOMEPAGE"]?.let {
            if (it == "TODO") out += "note: TERMUX_PKG_HOMEPAGE is TODO: it isn't in the source; ask the user for it rather than guessing."
            else if (!it.startsWith("https://") && !it.startsWith("http://")) out += "error: TERMUX_PKG_HOMEPAGE must be a URL."
            else if (Regex("""/releases/download/|\.(tar\.(gz|xz|bz2|zst)|tgz|zip)$""").containsMatchIn(it)) {
                out += "error: TERMUX_PKG_HOMEPAGE is a download link; it should be the project's page (e.g. https://github.com/OWNER/REPO)."
            }
        }
        if (v["TERMUX_PKG_DESCRIPTION"] == "TODO") out += "note: TERMUX_PKG_DESCRIPTION is TODO: it isn't in the source; ask the user for it rather than guessing."
        out += lintSteps(text, all)
        // TERMUX_PKG_PLATFORM_INDEPENDENT: files for another target on purpose (e.g. Windows libraries of a cross toolchain)
        all["TERMUX_PKG_SRCURL"]?.takeIf { all["TERMUX_PKG_PLATFORM_INDEPENDENT"] != "true" }?.let { url ->
            if (Regex("""(linux[-_](amd64|x86_64|x64|arm64|aarch64)|[-_](amd64|x86_64|aarch64)[-_.]|\.AppImage$|\.deb$|\.rpm$|[-_.](windows|win64|darwin|macos)[-_.])""", RegexOption.IGNORE_CASE).containsMatchIn(url)) {
                out += "error: TERMUX_PKG_SRCURL is a prebuilt program for another system. Termux builds from the source code " +
                    "(the release source tarball or the tag archive) for Android."
            }
        }
        for (dv in DEP_VARS) if (Regex("""(?m)^$dv=\(""").containsMatchIn(text)) out += "error: $dv is a comma-separated string (\"a, b\"), not an array."
        val code = text.lines().filter { !it.trim().startsWith("#") }.joinToString("\n")
        if (Regex("""(^|[\s;&|(])cargo\s+build\b""").containsMatchIn(code) && "CARGO_TARGET_NAME" !in code) {
            out += "error: cargo build needs --target \"\$CARGO_TARGET_NAME\" (and the binary is then in target/\$CARGO_TARGET_NAME/release/), " +
                "or it builds for the build machine instead of Android."
        }
        out += lintCalls(text, lists)
        // removing the package's own program or manual page (name guessed from the source URL)
        val name = v["TERMUX_PKG_SRCURL"]?.let { url ->
            Regex("""github\.com/[^/]+/([^/]+)/""").find(url)?.groupValues?.get(1)
                ?: Regex("""/([A-Za-z0-9_.+-]+?)-\$\{?TERMUX_PKG_VERSION""").find(url)?.groupValues?.get(1)
        }?.lowercase()
        if (name != null) {
            for (path in (v["TERMUX_PKG_RM_AFTER_INSTALL"] ?: "").split(Regex("\\s+")).filter { it.isNotEmpty() }) {
                if (path == "bin/$name" || path == "share/man/man1/$name.1") {
                    out += "error: TERMUX_PKG_RM_AFTER_INSTALL removes \"$path\", the package's own file."
                }
            }
        }
        return out
    }
}
