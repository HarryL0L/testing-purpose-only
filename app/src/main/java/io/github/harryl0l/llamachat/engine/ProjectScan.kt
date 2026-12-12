package io.github.harryl0l.llamachat.engine

import org.apache.commons.compress.archivers.ArchiveEntry
import org.apache.commons.compress.archivers.ArchiveInputStream
import org.apache.commons.compress.archivers.tar.TarArchiveEntry
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream
import org.apache.commons.compress.archivers.zip.ZipArchiveInputStream
import org.apache.commons.compress.compressors.bzip2.BZip2CompressorInputStream
import org.apache.commons.compress.compressors.gzip.GzipCompressorInputStream
import org.apache.commons.compress.compressors.xz.XZCompressorInputStream
import java.io.BufferedInputStream
import java.io.File
import java.io.InputStream
import java.security.MessageDigest

/** Unpacks uploaded source archives safely (no paths outside the folder, no links, size limits). */
object SourceArchive {
    private val ARCHIVE = Regex("""\.(tar\.gz|tgz|tar\.xz|txz|tar\.bz2|tbz2?|tar|zip)$""", RegexOption.IGNORE_CASE)

    fun isArchive(name: String) = ARCHIVE.containsMatchIn(name)

    /** File name without the archive extension ("kteatime-26.12.0.tar.xz" → "kteatime-26.12.0"). */
    fun baseName(name: String) = name.replace(ARCHIVE, "")

    class Result(val files: Int, val bytes: Long, val skipped: Int, val truncated: Boolean)

    /** SHA-256 of a file, as lowercase hex. */
    fun sha256(file: File): String {
        val md = MessageDigest.getInstance("SHA-256")
        file.inputStream().buffered().use { input ->
            val buf = ByteArray(1 shl 16)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                md.update(buf, 0, n)
            }
        }
        return md.digest().joinToString("") { "%02x".format(it) }
    }

    /**
     * Extracts [archive] into [dest]. Only regular files and folders are written; anything that
     * would land outside [dest], links and device files are skipped. Stops at [maxBytes] /
     * [maxFiles] (a source tree that big isn't read whole anyway).
     */
    fun extract(archive: File, dest: File, maxBytes: Long = 400L shl 20, maxFiles: Int = 40_000): Result {
        dest.mkdirs()
        val root = dest.canonicalFile
        var files = 0
        var bytes = 0L
        var skipped = 0
        var truncated = false
        open(archive).use { input ->
            while (true) {
                val e: ArchiveEntry = input.nextEntry ?: break
                if (!input.canReadEntryData(e)) { skipped++; continue }
                val out = File(root, e.name).canonicalFile
                if (out.path != root.path && !out.path.startsWith(root.path + File.separator)) { skipped++; continue }
                if (e.isDirectory) { out.mkdirs(); continue }
                if (e is TarArchiveEntry && !e.isFile) { skipped++; continue } // links, devices, fifos
                if (files >= maxFiles || bytes + e.size > maxBytes) { truncated = true; break }
                out.parentFile?.mkdirs()
                out.outputStream().use { o -> bytes += input.copyTo(o) }
                files++
            }
        }
        return Result(files, bytes, skipped, truncated)
    }

    private fun open(archive: File): ArchiveInputStream<*> {
        val name = archive.name.lowercase()
        val raw: InputStream = BufferedInputStream(archive.inputStream(), 1 shl 16)
        return when {
            name.endsWith(".zip") -> ZipArchiveInputStream(raw)
            name.endsWith(".tar.gz") || name.endsWith(".tgz") -> TarArchiveInputStream(GzipCompressorInputStream(raw, true))
            name.endsWith(".tar.xz") || name.endsWith(".txz") -> TarArchiveInputStream(XZCompressorInputStream(raw, true))
            name.endsWith(".tar.bz2") || name.endsWith(".tbz2") || name.endsWith(".tbz") ->
                TarArchiveInputStream(BZip2CompressorInputStream(raw, true))
            else -> TarArchiveInputStream(raw)
        }
    }
}

/** What the app found out about an uploaded project: the facts a recipe needs, read from its files. */
data class ProjectFacts(
    val name: String,
    val version: String?,
    val archive: String?,
    val sha256: String?,
    /** the download URL, when the user's message gives one for this archive */
    val srcUrl: String?,
    val homepage: String?,
    val description: String?,
    /** SPDX names, main license first */
    val licenses: List<String>,
    val licenseSource: String?,
    /** "cmake", "cmake+ecm", "meson", "autotools", "autotools-no-configure", "cargo", "go", "python", "make", "node", "zig", "unknown" */
    val buildSystem: String,
    val depends: List<String>,
    val buildDepends: List<String>,
    /** libraries used only with an option or on another platform: (upstream name, Termux package or null) */
    val optional: List<String>,
    /** upstream dependency names with no Termux package found (shown to the model as "check by hand") */
    val unmatched: List<String>,
    val options: List<String>,
    val notes: List<String>,
    /** folder (inside the workspace) holding the source */
    val sourceDir: String?,
    /** TERMUX_PKG_EXTRA_MAKE_ARGS a plain Makefile needs (it sets PREFIX, CC… itself) */
    val makeArgs: String? = null,
    /** the project's repository (https://host/owner/repo), found in its files */
    val repo: String? = null,
    /** a download URL worked out from [repo] (not certain: the tag name is guessed), and how */
    val srcUrlGuess: String? = null,
    val srcUrlHow: String? = null,
    /** configure options real Termux recipes set for this kind of option (tests, docs, examples… off) */
    val termuxArgs: List<String> = emptyList(),
)

/** The draft recipe the app writes from [ProjectFacts]: everything that is known for certain. */
fun ProjectFacts.draftRecipe(): String = buildString {
    fun q(v: String) = "\"" + v.replace("\"", "\\\"") + "\""
    appendLine("TERMUX_PKG_HOMEPAGE=" + (homepage ?: repo ?: "TODO"))
    appendLine("TERMUX_PKG_DESCRIPTION=" + q(description ?: "TODO"))
    appendLine("TERMUX_PKG_LICENSE=" + q(licenses.joinToString(", ").ifEmpty { "TODO" }))
    appendLine("TERMUX_PKG_MAINTAINER=\"@termux\"")
    appendLine("TERMUX_PKG_VERSION=" + q(version ?: "TODO"))
    appendLine("TERMUX_PKG_SRCURL=" + q(srcUrl ?: srcUrlGuess ?: "TODO"))
    appendLine("TERMUX_PKG_SHA256=" + (sha256 ?: "TODO"))
    if (depends.isNotEmpty()) appendLine("TERMUX_PKG_DEPENDS=" + q(depends.joinToString(", ")))
    if (buildDepends.isNotEmpty()) appendLine("TERMUX_PKG_BUILD_DEPENDS=" + q(buildDepends.joinToString(", ")))
    if (makeArgs != null) appendLine("TERMUX_PKG_EXTRA_MAKE_ARGS=" + q(makeArgs))
    when (buildSystem) {
        "make", "cargo", "go" -> appendLine("TERMUX_PKG_BUILD_IN_SRC=true")
    }
    if (termuxArgs.isNotEmpty() && buildSystem != "cmake+ecm") appendLine("TERMUX_PKG_EXTRA_CONFIGURE_ARGS=\"\n" + termuxArgs.joinToString("\n") + "\n\"")
    when (buildSystem) {
        "cmake+ecm" -> {
            appendLine("TERMUX_PKG_EXTRA_CONFIGURE_ARGS=\"\n" + (listOf("-DCMAKE_SYSTEM_NAME=Linux", "-DKDE_INSTALL_QMLDIR=lib/qt6/qml", "-DKDE_INSTALL_QTPLUGINDIR=lib/qt6/plugins") + termuxArgs).joinToString("\n") + "\n\"")
            appendLine()
            appendLine("termux_step_pre_configure() {")
            appendLine("\tif [[ \"\$TERMUX_ON_DEVICE_BUILD\" == \"false\" ]]; then")
            appendLine("\t\tTERMUX_PKG_EXTRA_CONFIGURE_ARGS+=\" -DKF6_HOST_TOOLING=\$TERMUX_PREFIX/opt/kf6/cross/lib/cmake/\"")
            appendLine("\tfi")
            appendLine("}")
        }
        "autotools-no-configure" -> {
            appendLine()
            appendLine("termux_step_pre_configure() {")
            appendLine(if (notes.any { "autogen.sh" in it }) "\t./autogen.sh" else "\tautoreconf -fi")
            appendLine("}")
        }
        "cargo" -> {
            appendLine()
            appendLine("termux_step_make() {")
            appendLine("\ttermux_setup_rust")
            appendLine("\tcargo build --jobs \"\$TERMUX_PKG_MAKE_PROCESSES\" --target \"\$CARGO_TARGET_NAME\" --release")
            appendLine("}")
            appendLine()
            appendLine("termux_step_make_install() {")
            appendLine("\tinstall -Dm700 -t \"\$TERMUX_PREFIX/bin\" \"target/\$CARGO_TARGET_NAME/release/$name\"")
            appendLine("}")
        }
        "go" -> {
            appendLine()
            appendLine("termux_step_make() {")
            appendLine("\ttermux_setup_golang")
            appendLine("\tgo build -o $name")
            appendLine("}")
            appendLine()
            appendLine("termux_step_make_install() {")
            appendLine("\tinstall -Dm700 -t \"\$TERMUX_PREFIX/bin\" $name")
            appendLine("}")
        }
    }
}

/** The facts as the model reads them: short, each with the recipe line it means. */
/**
 * The facts as the model reads them, kept short (every token is prefill time on a phone): only what
 * the draft recipe doesn't already show. [draftProblems] are the checks' findings on the draft:
 * when it has none, the model is asked to confirm it instead of writing it out again, and gets no
 * reference recipe or option list (they only matter for changes).
 */
fun ProjectFacts.promptText(similar: Pair<String, String>?, draftProblems: List<String>? = null): String = buildString {
    val clean = draftProblems != null && draftProblems.none { it.startsWith("error") || it.startsWith("warning") }
    fun line(s: String) = appendLine(if (s.length > 300) s.take(297) + "…" else s)
    line("The user uploaded the source of $name${version?.let { " $it" } ?: ""}" + (sourceDir?.let { ", unpacked in the workspace folder $it" } ?: "") + ".")
    line("What the app read from its files (correct; keep these values):")
    line("- build system: " + when (buildSystem) {
        "cmake" -> "CMake (the Termux build system configures and builds it by itself)"
        "cmake+ecm" -> "CMake with KDE extra-cmake-modules"
        "meson" -> "Meson (configured and built automatically)"
        "autotools" -> "autotools with a ready ./configure (run automatically)"
        "autotools-no-configure" -> "autotools without ./configure (needs autoreconf -fi or ./autogen.sh first)"
        "cargo" -> "Rust / Cargo (termux_setup_rust, cargo build --target \$CARGO_TARGET_NAME)"
        "go" -> "Go (termux_setup_golang, go build)"
        "make" -> "a plain Makefile (no configure step)"
        "python" -> "Python package (pip)"
        "node" -> "Node.js package"
        "zig" -> "Zig (termux_setup_zig)"
        else -> "not recognised"
    } + (licenseSource?.let { "; license read from $it" } ?: ""))
    if (srcUrl == null && srcUrlGuess != null) line("- the download URL is worked out from the project's repository ($srcUrlHow); the checksum is the uploaded file's, so tell the user it only matches if it's the same file.")
    if (srcUrl == null && srcUrlGuess == null) line("- no download URL in the source or the message: TERMUX_PKG_SRCURL stays TODO; ask the user where the file comes from.")
    if (unmatched.isNotEmpty()) line("- needed but not found among Termux packages (check by hand): ${unmatched.joinToString(", ")}")
    if (optional.isNotEmpty()) line("- optional libraries, left out: ${optional.take(8).joinToString(", ") { it.substringBefore(" →") }}")
    if (!clean && options.isNotEmpty()) line("- options the source offers (defaults are what Termux builds; add one only for a reason): ${options.take(8).joinToString("; ") { it.substringBefore("  (") }}")
    // notes the draft already carries out (make args, the KDE pattern) are left out
    notes.filter { (!it.startsWith("The Makefile sets") || makeArgs == null) && !it.startsWith("KDE project") }.forEach { line("- $it") }
    appendLine()
    if (clean) {
        line("The app wrote build.sh from these facts and it passes all the checks" +
            (if (draftProblems!!.isNotEmpty()) " (notes: ${draftProblems.joinToString(" ") { it.removePrefix("note: ") }.take(240)})" else "") + ":")
    } else {
        line("The app wrote build.sh from these facts; the checks still report: ${draftProblems?.joinToString(" ")?.take(400) ?: "(not checked)"}")
    }
    appendLine("```file build.sh")
    append(draftRecipe())
    appendLine("```")
    if (clean) {
        line("Don't write the file out again. Reply in a few sentences: what the package is and what the user should still check (any TODO, the download URL). " +
            "Only if something in it is wrong, reply with the complete corrected build.sh.")
    } else {
        line("Fix what the checks report, keep the other values, and reply with the complete build.sh.")
        similar?.let { (n, text) ->
            appendLine()
            line("A real Termux recipe of the same kind ($n), for reference:")
            appendLine("```sh")
            appendLine(text.trim().lines().filter { it.isNotBlank() }.joinToString("\n") { if (it.length > 160) it.take(157) + "…" else it }.take(1200))
            appendLine("```")
        }
    }
}

/**
 * Reads an unpacked source tree the way a packager would: build files for the build system,
 * dependencies and options; LICENSE / LICENSES/ / SPDX headers for the license; metadata files for
 * the homepage and description. Everything is plain text parsing, no code from the project runs.
 */
object ProjectScanner {
    private const val MAX_READ = 400_000

    private fun read(f: File): String = runCatching {
        if (!f.isFile) "" else f.inputStream().use { String(it.readNBytes(MAX_READ), Charsets.UTF_8) }
    }.getOrDefault("")

    /** The download URL in [request] that ends with [archive]'s name, with the version as \${TERMUX_PKG_VERSION}. */
    fun urlFor(archive: String?, version: String?, request: String): String? {
        if (archive == null) return null
        val u = Regex("""https?://\S+""").findAll(request).map { it.value.trimEnd('.', ',', ')', '>') }.firstOrNull { it.endsWith("/$archive") } ?: return null
        return if (version != null) u.replace(version, "\${TERMUX_PKG_VERSION}") else u
    }

    /** The folder an archive unpacked into: its single top-level folder, if it has one. */
    fun projectRoot(dir: File): File {
        val kids = dir.listFiles()?.filter { !it.name.startsWith(".") } ?: return dir
        return if (kids.size == 1 && kids[0].isDirectory) kids[0] else dir
    }

    private val NAME_VERSION = Regex("""^(.+?)[-_]v?(\d+(?:\.\d+)*(?:[-.]?(?:rc|beta|alpha|pre)\d*)?[a-z]?)$""", RegexOption.IGNORE_CASE)

    fun scan(root: File, archiveName: String?, sha256: String?, request: String, lists: TermuxLint.Lists?, sourceDir: String?): ProjectFacts {
        val notes = mutableListOf<String>()
        val base = archiveName?.let { SourceArchive.baseName(it) } ?: root.name
        val nv = NAME_VERSION.find(base)
        var name = (nv?.groupValues?.get(1) ?: base).lowercase()
        var version = nv?.groupValues?.get(2)

        val cmake = read(File(root, "CMakeLists.txt"))
        val mesonBuild = read(File(root, "meson.build"))
        val configureAc = read(File(root, "configure.ac")).ifEmpty { read(File(root, "configure.in")) }
        val cargo = read(File(root, "Cargo.toml"))
        val goMod = read(File(root, "go.mod"))
        val pyproject = read(File(root, "pyproject.toml"))
        val setupPy = read(File(root, "setup.py"))
        val packageJson = read(File(root, "package.json"))
        val hasConfigure = File(root, "configure").isFile
        val makefile = listOf("Makefile", "makefile", "GNUmakefile").map { File(root, it) }.firstOrNull { it.isFile }

        val buildSystem = when {
            cmake.isNotEmpty() -> if (Regex("""find_package\s*\(\s*ECM\b""").containsMatchIn(cmake)) "cmake+ecm" else "cmake"
            mesonBuild.isNotEmpty() -> "meson"
            hasConfigure -> "autotools"
            configureAc.isNotEmpty() -> "autotools-no-configure"
            cargo.isNotEmpty() -> "cargo"
            goMod.isNotEmpty() -> "go"
            File(root, "build.zig").isFile -> "zig"
            pyproject.isNotEmpty() || setupPy.isNotEmpty() -> "python"
            packageJson.isNotEmpty() -> "node"
            makefile != null -> "make"
            else -> "unknown"
        }

        // dependencies, as upstream names, then mapped to Termux packages
        val wanted = LinkedHashSet<String>()      // Termux names, runtime
        val buildOnly = LinkedHashSet<String>()   // Termux names, build time
        val unmatched = LinkedHashSet<String>()
        val optional = LinkedHashSet<String>()
        val options = mutableListOf<String>()
        val pkgs = lists?.packages ?: emptySet()
        fun add(termux: String?, upstream: String, build: Boolean = false) {
            when {
                termux == null -> {}
                termux.isEmpty() -> {}
                pkgs.isNotEmpty() && termux !in pkgs -> unmatched += upstream
                build -> buildOnly += termux
                else -> wanted += termux
            }
        }
        fun pkgConfig(module: String, build: Boolean = false) {
            val m = module.trim().substringBefore(' ').substringBefore('>').substringBefore('<').substringBefore('=').trim()
            if (m.isEmpty() || m.startsWith("$")) return
            add(DepMap.forPkgConfig(m, pkgs) ?: run { unmatched += m; null }, m, build)
        }

        val cmakeAll = if (cmake.isNotEmpty()) cmakeTexts(root) else ""
        if (cmakeAll.isNotEmpty()) {
            for ((cmd, call, conds) in cmakeWalk(cmakeAll)) {
                if (conds.any { c -> OTHER_PLATFORM.containsMatchIn(c) && !c.trimStart().startsWith("NOT") }) continue
                val conditional = conds.any { c -> !Regex("""^\s*(NOT\s*\(?\s*)?(UNIX|LINUX|ANDROID|CMAKE_SYSTEM_NAME\s+STREQUAL\s+"?Linux"?)\b""").containsMatchIn(c) }
                if (cmd == "pkg_check_modules" || cmd == "pkg_search_module") {
                    call.split(Regex("""\s+""")).drop(1).filter { it.isNotEmpty() && it.uppercase() != it && !it.startsWith(">") && !it.startsWith("<") && !it.startsWith("=") && !it.startsWith("$") }
                        .forEach { m -> if (conditional || "REQUIRED" !in call) optional += m + (DepMap.forPkgConfig(m, pkgs)?.takeIf { it.isNotEmpty() }?.let { " → $it" } ?: "") else pkgConfig(m) }
                    continue
                }
                val args = call.split(Regex("""\s+""")).filter { it.isNotEmpty() }
                if (args.isEmpty()) continue
                val pkg = args[0]
                val isOptional = conditional || ("REQUIRED" !in args && pkg !in setOf("Qt6", "KF6", "Qt5", "KF5", "ECM"))
                val comps = componentsOf(args)
                when (pkg) {
                    "ECM" -> add("extra-cmake-modules", pkg, build = true)
                    "Qt6", "Qt5" -> comps.forEach { c -> DepMap.forQt(c, pkgs)?.let { (n, b) -> if (isOptional && !b) optional += "Qt6$c → $n" else add(n, "Qt6$c", b) } ?: run { unmatched += "Qt6$c" } }
                    "KF6", "KF5" -> comps.forEach { c -> DepMap.forKf(c, pkgs)?.let { (n, b) -> if (isOptional && !b) optional += "KF6$c → $n" else add(n, "KF6$c", b) } ?: run { unmatched += "KF6$c" } }
                    else -> {
                        val mapped = when {
                            pkg.startsWith("Qt6") -> DepMap.forQt(pkg.removePrefix("Qt6"), pkgs)
                            pkg.startsWith("KF6") -> DepMap.forKf(pkg.removePrefix("KF6"), pkgs)
                            else -> DepMap.forCmake(pkg, pkgs)?.let { it to (pkg in DepMap.CMAKE_BUILD_ONLY) }
                        }
                        when {
                            pkg in DepMap.CMAKE_IGNORE -> {}
                            mapped == null -> if (isOptional) optional += pkg else unmatched += pkg
                            mapped.second -> add(mapped.first, pkg, true)
                            isOptional -> optional += "$pkg → ${mapped.first}"
                            else -> add(mapped.first, pkg)
                        }
                    }
                }
            }
            for (call in cmakeCalls(cmake, "option")) {
                val m = Regex("""^(\w+)\s+"([^"]*)"\s*(\S+)?""").find(call.trim()) ?: continue
                if (options.none { it.startsWith("-D${m.groupValues[1]}=") }) options += "-D${m.groupValues[1]}=${m.groupValues[3].ifEmpty { "OFF" }}  (${m.groupValues[2].take(60)})"
            }
            val langs = Regex("""project\s*\(([^)]*)\)""", RegexOption.IGNORE_CASE).find(cmake)?.groupValues?.get(1) ?: ""
            if (Regex("""\bCXX\b""").containsMatchIn(langs) || hasCxxSources(root)) add("libc++", "C++")
            Regex("""HOMEPAGE_URL\s+"?([^\s")]+)""").find(cmake)?.let { notes += "homepage:" + it.groupValues[1] }
            Regex("""DESCRIPTION\s+"([^"]+)"""").find(langs)?.let { notes += "description:" + it.groupValues[1] }
            if (version == null) Regex("""project\s*\(\s*\w+[^)]*VERSION\s+([\d.]+)""", RegexOption.IGNORE_CASE).find(cmake)?.let { version = it.groupValues[1] }
        }
        if (mesonBuild.isNotEmpty()) {
            val all = mesonTexts(root)
            Regex("""dependency\s*\(\s*'([^']+)'([^)]*)\)""").findAll(all).forEach { m ->
                val name0 = m.groupValues[1]
                val optional = Regex("""required\s*:\s*(false|get_option)""").containsMatchIn(m.groupValues[2])
                val mapped = DepMap.forPkgConfig(name0, pkgs)
                when {
                    name0 in DepMap.MESON_IGNORE -> {}
                    mapped == null -> unmatched += name0 + if (optional) " (optional)" else ""
                    optional -> unmatched += "$name0 (optional → $mapped)"
                    else -> add(mapped, name0)
                }
            }
            if (Regex("""project\s*\([^)]*'cpp'""", RegexOption.DOT_MATCHES_ALL).containsMatchIn(mesonBuild) || hasCxxSources(root)) add("libc++", "C++")
            for (f in listOf("meson_options.txt", "meson.options")) {
                Regex("""option\s*\(\s*'([^']+)'[^)]*?type\s*:\s*'(\w+)'(?:[^)]*?value\s*:\s*([^,)]+))?""", RegexOption.DOT_MATCHES_ALL)
                    .findAll(read(File(root, f))).forEach { m -> options += "-D${m.groupValues[1]}=${m.groupValues[3].trim().trim('\'').ifEmpty { "…" }}  (${m.groupValues[2]})" }
            }
            if (version == null) Regex("""version\s*:\s*'([\d.]+)'""").find(mesonBuild)?.let { version = it.groupValues[1] }
        }
        if (configureAc.isNotEmpty()) {
            for ((macro, args, conditional) in autoconfWalk(configureAc)) {
                val a = args.split(',').map { it.trim().removePrefix("[").removeSuffix("]").trim() }
                val names: List<Pair<String, String?>> = when (macro) {
                    "PKG_CHECK_MODULES" -> a.getOrNull(1).orEmpty().split(Regex("""\s+""")).filter { it.isNotEmpty() && it[0].isLetter() }
                        .map { it to DepMap.forPkgConfig(it, pkgs) }
                    "AC_CHECK_LIB" -> listOf(a.getOrNull(0).orEmpty()).filter { it.isNotEmpty() && it[0].isLetter() && it !in DepMap.SYSTEM_LIBS }
                        .map { "lib$it" to DepMap.forLib(it, pkgs) }
                    "AC_SEARCH_LIBS" -> a.getOrNull(1).orEmpty().split(Regex("""\s+""")).filter { it.isNotEmpty() && it[0].isLetter() && it !in DepMap.SYSTEM_LIBS }
                        .map { "lib$it" to DepMap.forLib(it, pkgs) }
                    else -> emptyList()
                }
                for ((up, termux) in names) when {
                    termux == "" -> {}
                    conditional -> optional += up + (termux?.takeIf { it != up }?.let { " → $it" } ?: "")
                    termux == null -> unmatched += up
                    else -> add(termux, up)
                }
            }
            Regex("""AC_ARG_(ENABLE|WITH)\s*\(\s*\[?([\w-]+)\]?""").findAll(configureAc).forEach { m ->
                options += (if (m.groupValues[1] == "ENABLE") "--enable-" else "--with-") + m.groupValues[2]
            }
            if (Regex("""\bncurses|curses\b""").containsMatchIn(configureAc) && "ncurses" in pkgs) add("ncurses", "curses")
            if (Regex("""AC_PROG_CXX\b""").containsMatchIn(configureAc) && hasCxxSources(root)) add("libc++", "C++")
            if (!hasConfigure) {
                buildOnly += listOf("autoconf", "automake").filter { pkgs.isEmpty() || it in pkgs }
                notes += if (File(root, "autogen.sh").isFile) "There is no ./configure yet (a git snapshot): run ./autogen.sh in termux_step_pre_configure."
                else "There is no ./configure yet (a git snapshot): run autoreconf -fi in termux_step_pre_configure."
            }
            if (version == null) Regex("""AC_INIT\s*\(\s*\[?[^\],]+\]?\s*,\s*\[?([\d.]+)""").find(configureAc)?.let { version = it.groupValues[1] }
        }
        if (cargo.isNotEmpty()) {
            toml(cargo, "package", "name")?.let { if (archiveName == null) name = it }
            if (version == null) version = toml(cargo, "package", "version")
            toml(cargo, "package", "homepage")?.let { notes += "homepage:$it" }
            toml(cargo, "package", "repository")?.let { notes += "repository:$it" }
            toml(cargo, "package", "description")?.let { notes += "description:$it" }
            toml(cargo, "package", "license")?.let { notes += "license:$it" }
            for ((crate, pkg) in DepMap.CRATES) if (Regex("""(?m)^\s*$crate\s*=""").containsMatchIn(cargo) && (pkgs.isEmpty() || pkg in pkgs)) {
                notes += "The crate $crate links to a system library: add $pkg to TERMUX_PKG_DEPENDS if it isn't built in (vendored)."
            }
            if (Regex("""edition\s*=\s*"2024"""").containsMatchIn(cargo)) notes += "Rust edition 2024: needs a recent Rust (Termux's termux_setup_rust has one)."
        }
        if (goMod.isNotEmpty()) {
            Regex("""(?m)^module\s+(\S+)""").find(goMod)?.let { notes += "Go module: ${it.groupValues[1]}" }
            Regex("""(?m)^go\s+([\d.]+)""").find(goMod)?.let { notes += "Go version required: ${it.groupValues[1]}" }
            Regex("""(?m)^\s*github\.com/mattn/go-sqlite3\b""").find(goMod)?.let { notes += "Uses cgo (go-sqlite3): needs CGO_ENABLED=1." }
        }
        if (packageJson.isNotEmpty()) {
            Regex(""""description"\s*:\s*"([^"]+)"""").find(packageJson)?.let { notes += "description:" + it.groupValues[1] }
            Regex(""""license"\s*:\s*"([^"]+)"""").find(packageJson)?.let { notes += "license:" + it.groupValues[1] }
            Regex(""""homepage"\s*:\s*"([^"]+)"""").find(packageJson)?.let { notes += "homepage:" + it.groupValues[1] }
        }
        if (pyproject.isNotEmpty()) {
            toml(pyproject, "project", "description")?.let { notes += "description:$it" }
            Regex("""(?m)^license\s*=\s*(?:\{\s*text\s*=\s*)?"([^"]+)"""").find(pyproject)?.let { notes += "license:" + it.groupValues[1] }
        }
        var makeArgs: String? = null
        if (buildSystem == "make" && makefile != null) {
            val mk = read(makefile)
            val vars = listOf("PREFIX", "prefix", "DESTDIR", "CC", "CFLAGS", "LDFLAGS", "MANDIR").filter { Regex("""(?m)^\s*$it\s*[?:]?=""").containsMatchIn(mk) }
            // make arguments beat the Makefile's own values (the environment doesn't, except for ?=)
            val args = mutableListOf<String>()
            fun set(v: String) = Regex("""(?m)^\s*$v\s*:?=\s*(.*)$""").find(mk)?.groupValues?.get(1)?.trim()
            listOf("PREFIX", "prefix").firstOrNull { set(it) != null }?.let { args += "$it=\$TERMUX_PREFIX" }
            if (set("CC") != null) args += "CC=\$CC"
            for (v in listOf("MANDIR", "mandir", "MAN_DIR")) {
                val cur = set(v) ?: continue
                if ('$' !in cur && cur.startsWith("/")) args += "$v=\$TERMUX_PREFIX/share/man" + (if (cur.trimEnd('/').endsWith("man1")) "/man1" else "")
            }
            if (args.isNotEmpty()) makeArgs = args.joinToString(" ")
            if (vars.isNotEmpty()) notes += "The Makefile sets ${vars.joinToString(", ")}: the Termux values are in TERMUX_PKG_EXTRA_MAKE_ARGS (the build system passes them to make and make install)."
            if (Regex("""\bncurses|lcurses\b""").containsMatchIn(mk) && "ncurses" in pkgs) add("ncurses", "curses")
            if (hasCxxSources(root)) add("libc++", "C++")
        }

        // license: REUSE LICENSES/, then LICENSE/COPYING files, then metadata, then SPDX headers
        val (licenses, licenseSource) = detectLicenses(root, notes)

        // homepage and description: AppStream metadata, then build metadata, then README
        val appdata = root.listFiles()?.firstOrNull { it.name.endsWith(".appdata.xml") || it.name.endsWith(".metainfo.xml") }?.let(::read) ?: ""
        val homepage = Regex("""<url type="homepage">([^<]+)</url>""").find(appdata)?.groupValues?.get(1)
            ?: notes.firstOrNull { it.startsWith("homepage:") }?.substringAfter(':')
            ?: notes.firstOrNull { it.startsWith("repository:") }?.substringAfter(':')
            // a forge URL in the request (even a download link): the project page is https://host/owner/repo
            ?: request.let { Regex("""https?://(github\.com|gitlab\.com|codeberg\.org|invent\.kde\.org)/([\w.-]+)/([\w.-]+)""").find(it) }
                ?.let { m -> "https://${m.groupValues[1]}/${m.groupValues[2]}/${m.groupValues[3].removeSuffix(".git")}" }
        val description = Regex("""<summary>([^<]+)</summary>""").find(appdata)?.groupValues?.get(1)
            ?: notes.firstOrNull { it.startsWith("description:") }?.substringAfter(':')
            ?: readmeSummary(root)
        notes.removeAll { it.startsWith("homepage:") || it.startsWith("repository:") || it.startsWith("description:") || it.startsWith("license:") }

        val srcUrl = urlFor(archiveName, version, request)
        val repo = findRepo(root, name, request)
        val (guess, how) = if (srcUrl == null) guessUrl(root, repo, name, version, archiveName, buildSystem) else (null to null)
        val termuxArgs = termuxOff(options, cmake, buildSystem)
        // libandroid-support adds what Bionic lacks for terminal programs (wcwidth, nl_langinfo…)
        if ("libandroid-support" in pkgs || pkgs.isEmpty()) {
            if (usesAny(root, Regex("""\b(wcwidth|wcswidth|nl_langinfo)\s*\("""))) add("libandroid-support", "wcwidth/nl_langinfo")
        }

        if (buildSystem == "cmake+ecm") {
            notes += "KDE project (extra-cmake-modules): copy the KDE recipe pattern below (EXTRA_CONFIGURE_ARGS with " +
                "-DCMAKE_SYSTEM_NAME=Linux and the KDE_INSTALL_* paths, and the KF6_HOST_TOOLING line in termux_step_pre_configure)."
            if (Regex("""find_package\s*\(\s*KF6DocTools""").containsMatchIn(cmakeAll) && "kf6-kdoctools" in pkgs) buildOnly += "kf6-kdoctools"
        }
        if (File(root, "po").isDirectory && buildSystem.startsWith("autotools")) notes += "Has translations (po/): gettext may be needed at build time."
        unmatched.removeAll { u -> u.substringBefore(' ') in setOf("Qt6Core", "Qt6Gui") }

        return ProjectFacts(
            name = name, version = version, archive = archiveName, sha256 = sha256, srcUrl = srcUrl,
            homepage = homepage, description = description?.trim()?.take(100),
            licenses = licenses, licenseSource = licenseSource, buildSystem = buildSystem,
            depends = wanted.sorted(), buildDepends = (buildOnly - wanted).sorted(),
            optional = optional.toList().take(25), unmatched = unmatched.toList().take(20), options = options.distinct().take(25), notes = notes.distinct(),
            sourceDir = sourceDir,
            makeArgs = makeArgs, repo = repo, srcUrlGuess = guess, srcUrlHow = how, termuxArgs = termuxArgs,
        )
    }

    private fun hasCxxSources(root: File): Boolean =
        root.walkTopDown().maxDepth(4).take(5000).any { it.isFile && (it.extension in setOf("cpp", "cc", "cxx", "hpp")) }

    private val SKIP_DIRS = Regex("""/(vendor|third_party|thirdparty|3rdparty|external|extern|node_modules|subprojects|deps|\.cargo|\.git)(/|$)""", RegexOption.IGNORE_CASE)
    private val SOURCE_EXT = setOf("c", "h", "cc", "cpp", "cxx", "hpp", "hh")

    /** Does a C/C++ file of the project (not vendored code) match [re]? */
    private fun usesAny(root: File, re: Regex): Boolean = root.walkTopDown().maxDepth(6)
        .filter { it.isFile && it.extension in SOURCE_EXT && !SKIP_DIRS.containsMatchIn(it.path) }
        .take(3000).any { re.containsMatchIn(read(it)) }

    private val FORGE_URL = Regex("""https?://(github\.com|gitlab\.com|codeberg\.org|invent\.kde\.org)/([A-Za-z0-9_.-]+)/([A-Za-z0-9_.-]+)""")

    private fun norm(s: String) = s.lowercase().replace(Regex("""[^a-z0-9]"""), "")

    /**
     * The project's own repository among the forge links in its files (and the user's message): the
     * one named like the project, mentioned most. Links to other projects (libraries, forks) are
     * named differently.
     */
    fun findRepo(root: File, name: String, request: String = ""): String? {
        val counts = HashMap<String, Int>()
        fun scanText(t: String, weight: Int) = FORGE_URL.findAll(t).forEach { m ->
            val repo = m.groupValues[3].removeSuffix(".git").trimEnd('.')
            if (repo.isEmpty()) return@forEach
            counts.merge("https://${m.groupValues[1]}/${m.groupValues[2]}/$repo", weight, Int::plus)
        }
        scanText(request, 100)
        Regex("""(?m)^module\s+((?:github\.com|gitlab\.com|codeberg\.org)/[\w.-]+/[\w.-]+)""").find(read(File(root, "go.mod")))?.let { scanText("https://" + it.groupValues[1], 50) }
        root.walkTopDown().maxDepth(4).filter { it.isFile && it.length() < 300_000 && !SKIP_DIRS.containsMatchIn(it.path) }
            .take(4000).forEach { f ->
                val ext = f.extension.lowercase()
                if (ext in setOf("png", "jpg", "gif", "ico", "svg", "ttf", "otf", "woff", "gz", "xz", "zip", "so", "a", "o", "lock")) return@forEach
                scanText(read(f), 1)
            }
        val n = norm(name)
        fun score(url: String): Int {
            val r = norm(url.substringAfterLast('/'))
            return when { r == n -> 3; n.endsWith(r) && r.length >= 3 -> 2; r.endsWith(n) && n.length >= 3 -> 2; else -> 0 }
        }
        return counts.entries.filter { score(it.key) > 0 }
            .maxWithOrNull(compareBy<Map.Entry<String, Int>>({ score(it.key) }, { it.value }))?.key
    }

    /**
     * Whether the project's tags are "v1.2.3" or "1.2.3", from its release notes (CHANGELOG, NEWS…):
     * true, false, or null when they don't say.
     */
    fun vTags(root: File, version: String): Boolean? {
        val docs = root.listFiles()?.filter { it.isFile && Regex("""^(change|news|release|history|changes)""", RegexOption.IGNORE_CASE).containsMatchIn(it.name) } ?: return null
        val v = Regex.escape(version)
        var withV = 0; var plain = 0
        for (f in docs) {
            val t = read(f).take(60_000)
            // links to tags are the best evidence (compare/v1.5…v1.6, releases/tag/1.6)
            Regex("""(?:compare/|/tag/|/tags/|/tree/|\.\.\.)(v?)$v(?![\w]|\.\d)""").findAll(t).forEach { if (it.groupValues[1] == "v") withV += 5 else plain += 5 }
            withV += Regex("""(?<![\w./])v$v(?![\w]|\.\d)""").findAll(t).count()
            plain += Regex("""(?m)^[#=*\s\[]*(?:version\s+|release\s+|what's new in version\s+)?$v(?![\w.])""", RegexOption.IGNORE_CASE).findAll(t).count()
        }
        return when { withV > 0 && withV >= plain -> true; plain > 0 -> false; else -> null }
    }

    /** A download URL for [version] from the repository, the way Termux recipes write them. */
    fun guessUrl(root: File, repo: String?, name: String, version: String?, archive: String?, buildSystem: String): Pair<String?, String?> {
        if (version == null) return null to null
        val vt = "\${TERMUX_PKG_VERSION}"
        // KDE Gear (YY.MM.P): the release service on download.kde.org
        if (buildSystem == "cmake+ecm" && Regex("""^(2\d|[3-9]\d)\.(04|08|12)\.\d+$""").matches(version)) {
            return "https://download.kde.org/stable/release-service/$vt/src/$name-$vt.tar.xz" to "a KDE Gear release (version YY.MM.P)"
        }
        if (repo == null) return null to null
        val host = repo.substringAfter("://").substringBefore('/')
        val repoName = repo.substringAfterLast('/')
        val v = vTags(root, version)
        val tag = if (v ?: (host == "github.com")) "v$vt" else vt
        val tagHow = when (v) { true -> "tags like v$version in its release notes"; false -> "tags like $version in its release notes"; null -> if (host == "github.com") "tag v$version assumed (what most GitHub recipes use); check it" else "tag $version assumed; check it" }
        // a release tarball (generated ./configure, or .xz/.bz2, which GitHub's tag archives never are)
        val release = archive != null && (archive.endsWith(".tar.xz") || archive.endsWith(".tar.bz2") ||
            (File(root, "configure").isFile && File(root, "configure.ac").isFile && File(root, "Makefile.in").isFile))
        val file = archive?.replace(version, vt)
        return when (host) {
            "github.com" -> if (release && file != null) "$repo/releases/download/$tag/$file" to "a release file of $repo; $tagHow"
                else "$repo/archive/refs/tags/$tag.tar.gz" to "the tag archive of $repo; $tagHow"
            "gitlab.com" -> "$repo/-/archive/$tag/$repoName-$tag.tar.gz" to "the tag archive of $repo; $tagHow"
            "codeberg.org" -> "$repo/archive/$tag.tar.gz" to "the tag archive of $repo; $tagHow"
            else -> null to null
        }
    }

    /** words in option names that Termux recipes switch off (counted over the 3,304 real recipes) */
    private val OFF_WORDS = setOf("TEST", "TESTS", "TESTING", "UNITTEST", "UNITTESTS", "EXAMPLE", "EXAMPLES", "DEMO", "DEMOS",
        "DOC", "DOCS", "DOCUMENTATION", "BENCHMARK", "BENCHMARKS", "BENCH", "BINDINGS", "WERROR", "SYSTEMD", "CCACHE",
        "COVERAGE", "SANITIZER", "SANITIZERS", "SANITIZE", "FUZZ", "FUZZING", "FUZZER")

    /** Options on by default that real recipes switch off: tests, examples, docs, benchmarks, -Werror… */
    fun termuxOff(options: List<String>, cmake: String, buildSystem: String): List<String> {
        val out = mutableListOf<String>()
        for (o in options) {
            val m = Regex("""^-D([\w-]+)=(\S*)""").find(o) ?: continue
            val (opt, value) = m.destructured
            val words = opt.uppercase().split('_', '-').toSet()
            if ((words intersect OFF_WORDS).isEmpty()) continue
            out += when (value.lowercase()) {
                "on", "true", "yes", "1" -> "-D$opt=" + (if (buildSystem == "meson") "false" else "OFF")
                "enabled", "auto" -> "-D$opt=disabled"
                else -> continue
            }
        }
        if (buildSystem.startsWith("cmake") && Regex("""include\s*\(\s*CTest\s*\)""", RegexOption.IGNORE_CASE).containsMatchIn(cmake) &&
            out.none { it.startsWith("-DBUILD_TESTING=") }) out += "-DBUILD_TESTING=OFF"
        return out
    }

    /** All CMakeLists.txt and *.cmake text of the project (top folders first, bounded). */
    private fun cmakeTexts(root: File): String = root.walkTopDown().maxDepth(4)
        .filter { it.isFile && (it.name == "CMakeLists.txt" || it.name.endsWith(".cmake")) && "/test" !in it.path.lowercase() && "/3rdparty" !in it.path.lowercase() }
        .take(200).joinToString("\n") { read(it) }

    private fun mesonTexts(root: File): String = root.walkTopDown().maxDepth(4)
        .filter { it.isFile && it.name == "meson.build" && "/test" !in it.path.lowercase() && "/subprojects" !in it.path }
        .take(200).joinToString("\n") { read(it) }

    /** The argument text of every `fn(...)` call in CMake code (balanced parentheses, comments removed). */
    fun cmakeCalls(text: String, fn: String): List<String> {
        val clean = text.lines().joinToString("\n") { l -> l.substringBefore('#').takeIf { '"' !in l } ?: l }
        val out = mutableListOf<String>()
        val re = Regex("""(?i)\b$fn\s*\(""")
        for (m in re.findAll(clean)) {
            var depth = 1
            var i = m.range.last + 1
            val start = i
            while (i < clean.length && depth > 0) {
                when (clean[i]) { '(' -> depth++; ')' -> depth-- }
                i++
            }
            if (depth == 0) out += clean.substring(start, i - 1).replace(Regex("""\s+"""), " ").trim()
        }
        return out
    }

    private val OTHER_PLATFORM = Regex("""\b(APPLE|WIN32|MSVC|MINGW|CYGWIN|HAIKU|BSD|FreeBSD|OpenBSD|NetBSD|MidnightBSD|DragonFly|Darwin|SunOS|Solaris|MACOS|IOS)\b""")

    /** find_package / pkg_check_modules calls in order, with the if() conditions around each one. */
    fun cmakeWalk(text: String): List<Triple<String, String, List<String>>> {
        val clean = text.lines().joinToString("\n") { l -> if ('"' in l) l else l.substringBefore('#') }
        val out = mutableListOf<Triple<String, String, List<String>>>()
        val stack = ArrayList<String>()
        val re = Regex("""(?i)\b(if|elseif|else|endif|find_package|pkg_check_modules|pkg_search_module)\s*\(""")
        var pos = 0
        while (true) {
            val m = re.find(clean, pos) ?: break
            var depth = 1
            var i = m.range.last + 1
            val start = i
            while (i < clean.length && depth > 0) { when (clean[i]) { '(' -> depth++; ')' -> depth-- }; i++ }
            val args = clean.substring(start, maxOf(start, i - 1)).replace(Regex("""\s+"""), " ").trim()
            when (m.groupValues[1].lowercase()) {
                "if" -> stack += args
                "elseif" -> if (stack.isNotEmpty()) stack[stack.lastIndex] = args
                "else" -> if (stack.isNotEmpty()) stack[stack.lastIndex] = "NOT (" + stack.last() + ")"
                "endif" -> if (stack.isNotEmpty()) stack.removeAt(stack.lastIndex)
                else -> out += Triple(m.groupValues[1].lowercase(), args, stack.toList())
            }
            pos = i
        }
        return out
    }

    /** PKG_CHECK_MODULES / AC_CHECK_LIB / AC_SEARCH_LIBS calls, and whether each sits inside a condition. */
    fun autoconfWalk(text: String): List<Triple<String, String, Boolean>> {
        val out = mutableListOf<Triple<String, String, Boolean>>()
        val lines = text.lines().map { it.substringBefore("dnl ").let { l -> if (l.trimStart().startsWith("#")) "" else l } }
        val src = lines.joinToString("\n")
        // shell if/case depth at each offset, and macro nesting (AS_IF, AS_CASE, AC_ARG_*, AC_DEFUN, checks' actions)
        val shellDepth = IntArray(src.length + 1)
        var d = 0
        var off = 0
        for (l in lines) {
            val opens = Regex("""(^|[;\s])(if|case)\s""").findAll(l).count()
            val closes = Regex("""(^|[;\s])(fi|esac)\b""").findAll(l).count()
            for (k in 0..l.length) if (off + k <= src.length) shellDepth[off + k] = d + opens
            d = maxOf(0, d + opens - closes)
            off += l.length + 1
        }
        val re = Regex("""\b(PKG_CHECK_MODULES|AC_CHECK_LIB|AC_SEARCH_LIBS)\s*\(""")
        val macroStack = ArrayList<String>()
        var i = 0
        while (i < src.length) {
            val c = src[i]
            if (c == '(') {
                val name = Regex("""([A-Za-z_][A-Za-z0-9_]*)\s*$""").find(src.substring(maxOf(0, i - 40), i))?.groupValues?.get(1) ?: ""
                if (re.matchesAt(src, maxOf(0, i - name.length - 2)) || name in setOf("PKG_CHECK_MODULES", "AC_CHECK_LIB", "AC_SEARCH_LIBS")) {
                    var depth = 1
                    var j = i + 1
                    while (j < src.length && depth > 0) { when (src[j]) { '(' -> depth++; ')' -> depth-- }; j++ }
                    val conditional = shellDepth[i] > 0 || macroStack.any { it.startsWith("AS_") || it.startsWith("AC_ARG_") || it == "AC_DEFUN" || it in setOf("PKG_CHECK_MODULES", "AC_CHECK_LIB", "AC_SEARCH_LIBS") || it.startsWith("m4_") }
                    out += Triple(name, src.substring(i + 1, maxOf(i + 1, j - 1)), conditional)
                }
                macroStack += name
            } else if (c == ')' && macroStack.isNotEmpty()) {
                macroStack.removeAt(macroStack.lastIndex)
            }
            i++
        }
        return out
    }

    private val CMAKE_KEYWORDS = setOf("REQUIRED", "COMPONENTS", "OPTIONAL_COMPONENTS", "CONFIG", "NO_MODULE", "QUIET", "EXACT", "MODULE", "GLOBAL", "NO_POLICY_SCOPE")

    private fun componentsOf(args: List<String>): List<String> {
        val i = args.indexOfFirst { it == "COMPONENTS" }
        val opt = args.indexOfFirst { it == "OPTIONAL_COMPONENTS" }
        val list = if (i >= 0) args.subList(i + 1, if (opt > i) opt else args.size) else args.drop(1)
        return list.filter { it !in CMAKE_KEYWORDS && !it.startsWith("$") && !it[0].isDigit() && it.first().isUpperCase() }
    }

    private fun toml(text: String, table: String, key: String): String? {
        val section = Regex("""(?ms)^\[$table]\s*$(.*?)(?=^\[|\z)""").find(text)?.groupValues?.get(1) ?: return null
        return Regex("""(?m)^$key\s*=\s*"([^"]*)"""").find(section)?.groupValues?.get(1)
    }

    private fun readmeSummary(root: File): String? {
        val f = root.listFiles()?.firstOrNull { it.name.lowercase().startsWith("readme") } ?: return null
        // paragraphs, each joined into one line: a sentence may wrap
        val paragraphs = read(f).split(Regex("""\n\s*\n""")).map { p -> p.lines().joinToString(" ") { it.trim() }.trim() }
        val p = paragraphs.firstOrNull {
            it.length >= 20 && '!' !in it.take(3) && !it.contains("install", true) && !it.contains("please", true) &&
                '|' !in it && !it.startsWith("#") && !it.startsWith("[") && !it.startsWith("<") && !it.startsWith("=") &&
                !it.startsWith("-") && !it.startsWith("*") && !it.startsWith("```") && !it.startsWith("    ")
        } ?: return null
        val plain = p.replace(Regex("""\[([^\]]*)]\([^)]*\)"""), "$1").replace(Regex("""[`*_]"""), "")
        val sentence = plain.split(Regex("""(?<=[a-z0-9)])\.\s""")).first().removeSuffix(".").trim()
        // a description is short and about the program, not the author ("I wrote…")
        if ("http" in sentence || sentence.length !in 15..100 || Regex("""\b(I|I'm|I've|my|we)\b""").containsMatchIn(sentence)) return null
        return sentence
    }

    /** SPDX names of the project's licenses, main one first, and where they were read. */
    fun detectLicenses(root: File, notes: List<String> = emptyList()): Pair<List<String>, String?> {
        // REUSE: LICENSES/<SPDX>.txt, ordered by how many source files use each identifier
        val reuse = File(root, "LICENSES").listFiles()?.map { it.name.substringBeforeLast('.') }
            ?.filter { it !in setOf("CC0-1.0", "BSD-2-Clause", "BSD-3-Clause", "MIT", "GFDL-1.2-or-later", "GFDL-1.3-or-later", "CC-BY-SA-4.0", "FSFAP", "LicenseRef-KDE-Accepted-GPL", "LicenseRef-KDE-Accepted-LGPL") }
            ?.ifEmpty { File(root, "LICENSES").listFiles()?.map { it.name.substringBeforeLast('.') }?.filter { !it.startsWith("CC") && !it.startsWith("GFDL") } }
        val headers = spdxCounts(root)
        if (!reuse.isNullOrEmpty()) {
            val ordered = reuse.sortedByDescending { headers[it] ?: 0 }
            return ordered to "LICENSES/ folder"
        }
        val files = root.listFiles()?.filter { f ->
            val n = f.name.uppercase()
            f.isFile && (n.startsWith("LICENSE") || n.startsWith("LICENCE") || n.startsWith("COPYING") || n == "UNLICENSE")
        }?.sortedBy { it.name.length } ?: emptyList()
        val found = files.mapNotNull { f -> identify(read(f))?.let { it to f.name } }
        if (found.isNotEmpty()) {
            var names = found.map { it.first }.distinct()
            // "or later": GPL headers say so in the sources; the license text alone doesn't
            names = names.map { n ->
                val later = "$n-or-later"
                if (n.startsWith("GPL") || n.startsWith("LGPL") || n.startsWith("AGPL")) {
                    val only = headers["$n-only"] ?: 0
                    val orLater = (headers[later] ?: 0) + (headers["$n+"] ?: 0)
                    when { orLater > only -> later; only > 0 -> "$n-only"; else -> n }
                } else n
            }
            return names to found.joinToString(", ") { it.second }
        }
        notes.firstOrNull { it.startsWith("license:") }?.substringAfter(':')?.let { meta ->
            return meta.split(Regex("""\s+(?:OR|AND|/)\s+|\s*/\s*""")).map { it.trim() }.filter { it.isNotEmpty() } to "package metadata"
        }
        if (headers.isNotEmpty()) return headers.entries.sortedByDescending { it.value }.take(2).map { it.key } to "SPDX headers in the sources"
        return emptyList<String>() to null
    }

    private fun spdxCounts(root: File): Map<String, Int> {
        val counts = HashMap<String, Int>()
        root.walkTopDown().maxDepth(5).filter { it.isFile && it.extension in setOf("c", "h", "cpp", "cc", "hpp", "rs", "go", "py", "js", "ts", "qml") }
            .take(400).forEach { f ->
                val head = runCatching { f.bufferedReader().use { r -> CharArray(2000).let { b -> String(b, 0, maxOf(0, r.read(b))) } } }.getOrDefault("")
                Regex("""SPDX-License-Identifier:\s*([^\n*]+)""").find(head)?.groupValues?.get(1)?.trim()?.let { expr ->
                    expr.split(Regex("""\s+(?:OR|AND)\s+""")).map { it.trim('(', ')', ' ') }.filter { it.isNotEmpty() && !it.startsWith("LicenseRef") }
                        .forEach { counts[it] = (counts[it] ?: 0) + 1 }
                }
            }
        return counts
    }

    /** The SPDX name for a license text, from its distinctive wording. */
    fun identify(text: String): String? {
        val full = text.take(20_000).replace(Regex("""\s+"""), " ")
        // the first GNU title decides: the GPL's own text mentions the LGPL further down
        val gnu = Regex("""GNU (AFFERO |LESSER |LIBRARY )?GENERAL PUBLIC LICENSE""", RegexOption.IGNORE_CASE).find(full.take(2000))
        if (gnu != null) {
            val after = full.substring(gnu.range.first).take(300)
            fun v(s: String) = after.contains(s, ignoreCase = true)
            return when (gnu.groupValues[1].trim().uppercase()) {
                "AFFERO" -> "AGPL-3.0"
                "LESSER", "LIBRARY" -> when { v("Version 3") -> "LGPL-3.0"; v("Version 2.1") -> "LGPL-2.1"; else -> "LGPL-2.0" }
                else -> if (v("Version 3")) "GPL-3.0" else "GPL-2.0"
            }
        }
        val t = full
        fun has(s: String) = t.contains(s, ignoreCase = true)
        return when {
            has("Apache License") && has("Version 2.0") -> "Apache-2.0"
            has("Mozilla Public License Version 2.0") || has("Mozilla Public License, v. 2.0") -> "MPL-2.0"
            has("Permission is hereby granted, free of charge") -> "MIT"
            has("Permission to use, copy, modify, and/or distribute this software for any purpose") ||
                has("Permission to use, copy, modify, and distribute this software for any purpose with or without fee") -> "ISC"
            has("Redistribution and use in source and binary forms") ->
                if (has("Neither the name") || has("names of its contributors may be used")) "BSD 3-Clause" else "BSD 2-Clause"
            has("This is free and unencumbered software released into the public domain") -> "Unlicense"
            has("This software is provided 'as-is', without any express or implied warranty") -> "ZLIB"
            has("DO WHAT THE FUCK YOU WANT TO PUBLIC LICENSE") -> "WTFPL"
            has("Boost Software License") -> "BSL-1.0"
            has("Creative Commons") && has("CC0") -> "CC0-1.0"
            else -> null
        }
    }
}

/** Upstream dependency names (CMake packages, pkg-config modules, libraries) → Termux package names. */
object DepMap {
    val CMAKE_IGNORE = setOf("Threads", "PkgConfig", "Git", "Doxygen", "Gettext", "Python3", "Python", "Perl", "ECM", "Sphinx",
        "GTest", "Catch2", "Qt6Test", "PythonInterp", "LATEX", "Intl", "Iconv", "FeatureSummary", "Wayland", "WaylandScanner")
    val CMAKE_BUILD_ONLY = setOf("ECM", "KF6DocTools", "Qt6LinguistTools", "Qt6Tools", "Qt6ShaderTools", "WaylandProtocols", "PlasmaWaylandProtocols")
    val MESON_IGNORE = setOf("threads", "dl", "m", "rt", "libdl")
    val SYSTEM_LIBS = setOf("m", "c", "dl", "pthread", "rt", "util", "resolv", "nsl", "socket", "log")

    private val CMAKE = mapOf(
        "CURL" to "libcurl", "OpenSSL" to "openssl", "ZLIB" to "zlib", "Curses" to "ncurses", "PNG" to "libpng",
        "JPEG" to "libjpeg-turbo", "Boost" to "boost", "LibArchive" to "libarchive", "SQLite3" to "libsqlite",
        "LibXml2" to "libxml2", "Freetype" to "freetype", "Fontconfig" to "fontconfig", "BZip2" to "libbz2",
        "LibLZMA" to "liblzma", "EXPAT" to "libexpat", "Lua" to "liblua54", "X11" to "libx11", "GIF" to "giflib",
        "TIFF" to "libtiff", "WebP" to "libwebp", "zstd" to "zstd", "Zstd" to "zstd", "LZ4" to "liblz4", "fmt" to "fmt",
        "spdlog" to "spdlog", "nlohmann_json" to "nlohmann-json", "yaml-cpp" to "yaml-cpp", "Readline" to "readline",
        "PCRE2" to "pcre2", "GMP" to "libgmp", "MPFR" to "libmpfr", "Eigen3" to "eigen", "SDL2" to "sdl2", "SDL3" to "sdl3",
        "OpenAL" to "openal-soft", "Vulkan" to "vulkan-loader", "OpenGL" to "mesa", "EGL" to "mesa", "Protobuf" to "libprotobuf",
        "gRPC" to "grpc", "LibSSH" to "libssh", "Libssh2" to "libssh2", "LibGit2" to "libgit2", "GLEW" to "glew", "glfw3" to "glfw",
        "PulseAudio" to "pulseaudio", "ALSA" to "alsa-lib", "FFTW3" to "fftw", "Taglib" to "taglib", "TagLib" to "taglib",
        "Qt6Keychain" to "qtkeychain", "QCoro6" to "qcoro", "KF6Kirigami" to "kf6-kirigami", "Plasma" to "libplasma",
        "KF6DocTools" to "kf6-kdoctools", "WaylandProtocols" to "wayland-protocols", "PlasmaWaylandProtocols" to "plasma-wayland-protocols",
        "Canberra" to "libcanberra", "Poppler" to "poppler", "Exiv2" to "exiv2", "LibRaw" to "libraw", "Gpgmepp" to "gpgme",
        "QGpgme" to "gpgme", "Phonon4Qt6" to "phonon-qt6", "KirigamiAddons" to "kirigami-addons", "Analitza6" to "analitza",
        "KDEGames6" to "libkdegames", "Libmpc" to "libmpc", "MPC" to "libmpc",
    )
    private val PKG_CONFIG = mapOf(
        "ncurses" to "ncurses", "ncursesw" to "ncurses", "tinfo" to "ncurses", "libcurl" to "libcurl", "openssl" to "openssl",
        "libssl" to "openssl", "libcrypto" to "openssl", "zlib" to "zlib", "liblzma" to "liblzma", "libzstd" to "zstd",
        "bzip2" to "libbz2", "glib-2.0" to "glib", "gio-2.0" to "glib", "gobject-2.0" to "glib", "gmodule-2.0" to "glib",
        "gthread-2.0" to "glib", "gio-unix-2.0" to "glib", "gtk+-3.0" to "gtk3", "gtk4" to "gtk4", "cairo" to "libcairo",
        "pango" to "pango", "pangocairo" to "pango", "x11" to "libx11", "xext" to "libxext", "xrandr" to "libxrandr",
        "xft" to "libxft", "xinerama" to "libxinerama", "xfixes" to "libxfixes", "xi" to "libxi", "xcb" to "libxcb",
        "freetype2" to "freetype", "fontconfig" to "fontconfig", "harfbuzz" to "harfbuzz", "libpng" to "libpng",
        "libjpeg" to "libjpeg-turbo", "libwebp" to "libwebp", "sqlite3" to "libsqlite", "libxml-2.0" to "libxml2",
        "expat" to "libexpat", "libpcre2-8" to "pcre2", "libpcre" to "pcre", "readline" to "readline", "libevent" to "libevent",
        "libuv" to "libuv", "json-c" to "json-c", "jansson" to "jansson", "libarchive" to "libarchive", "libssh2" to "libssh2",
        "libssh" to "libssh", "libgit2" to "libgit2", "dbus-1" to "dbus", "libnl-3.0" to "libnl", "libffi" to "libffi",
        "python3" to "python", "lua" to "liblua54", "lua5.4" to "liblua54", "sdl2" to "sdl2", "alsa" to "alsa-lib",
        "libpulse" to "pulseaudio", "libusb-1.0" to "libusb", "fftw3" to "fftw", "gnutls" to "gnutls", "nettle" to "nettle",
        "libsodium" to "libsodium", "yaml-0.1" to "libyaml", "wayland-client" to "libwayland", "wayland-server" to "libwayland",
        "egl" to "mesa", "gl" to "mesa", "vulkan" to "vulkan-loader", "libidn2" to "libidn2", "libunistring" to "libunistring",
        "libnghttp2" to "libnghttp2", "libcares" to "c-ares", "libseccomp" to "libseccomp", "uuid" to "libuuid",
        "libmagic" to "file", "libpcap" to "libpcap", "libedit" to "libedit", "libtirpc" to "libtirpc", "gmp" to "libgmp",
        "libnotify" to "libnotify", "libsecret-1" to "libsecret", "gdk-pixbuf-2.0" to "gdk-pixbuf", "librsvg-2.0" to "librsvg",
        "libsystemd" to "", "libudev" to "", "systemd" to "",
    )
    val CRATES = listOf("openssl-sys" to "openssl", "libgit2-sys" to "libgit2", "libz-sys" to "zlib", "libsqlite3-sys" to "libsqlite",
        "zstd-sys" to "zstd", "curl-sys" to "libcurl", "libssh2-sys" to "libssh2", "onig_sys" to "oniguruma", "pcre2-sys" to "pcre2")

    private fun existing(name: String, pkgs: Set<String>) = name.takeIf { pkgs.isEmpty() || it in pkgs }

    fun forCmake(pkg: String, pkgs: Set<String>): String? =
        CMAKE[pkg]?.let { existing(it, pkgs) } ?: existing(pkg.lowercase(), pkgs) ?: existing("lib" + pkg.lowercase(), pkgs)

    /** null = not known; "" = provided by the system (nothing to add). */
    fun forPkgConfig(module: String, pkgs: Set<String>): String? =
        PKG_CONFIG[module]?.let { if (it.isEmpty()) "" else existing(it, pkgs) }
            ?: existing(module.lowercase(), pkgs) ?: existing(module.lowercase().removePrefix("lib"), pkgs)
            ?: existing("lib" + module.lowercase(), pkgs)
            ?: Regex("""^(.*?)-?[\d.]+$""").find(module)?.groupValues?.get(1)?.let { forPkgConfig(it, pkgs) }

    fun forLib(lib: String, pkgs: Set<String>): String? = when (lib) {
        "ncurses", "ncursesw", "curses", "tinfo", "tinfow" -> existing("ncurses", pkgs)
        "z" -> existing("zlib", pkgs)
        "ssl", "crypto" -> existing("openssl", pkgs)
        "iconv" -> existing("libiconv", pkgs)
        "intl" -> existing("gettext", pkgs)
        else -> existing("lib$lib", pkgs) ?: existing(lib, pkgs)
    }

    private val QT_BASE = setOf("Core", "Gui", "Widgets", "Network", "DBus", "Concurrent", "Xml", "Sql", "Test", "PrintSupport",
        "OpenGL", "OpenGLWidgets", "Core5Compat_never")

    /** Qt6 component → (package, build-only). */
    fun forQt(c: String, pkgs: Set<String>): Pair<String, Boolean>? = when {
        c in QT_BASE -> "qt6-qtbase" to false
        c in setOf("Qml", "Quick", "QuickControls2", "QuickWidgets", "QuickTemplates2", "QmlModels") -> existing("qt6-qtdeclarative", pkgs)?.let { it to false }
        c in setOf("Svg", "SvgWidgets") -> existing("qt6-qtsvg", pkgs)?.let { it to false }
        c == "Core5Compat" -> existing("qt6-qt5compat", pkgs)?.let { it to false }
        c in setOf("LinguistTools", "Tools", "UiTools") -> existing("qt6-qttools", pkgs)?.let { it to (c == "LinguistTools") }
        c in setOf("WebEngineWidgets", "WebEngineCore", "WebEngineQuick") -> existing("qt6-qtwebengine", pkgs)?.let { it to false }
        c in setOf("Multimedia", "MultimediaWidgets") -> existing("qt6-qtmultimedia", pkgs)?.let { it to false }
        c == "TextToSpeech" -> existing("qt6-qtspeech", pkgs)?.let { it to false }
        c == "ShaderTools" -> existing("qt6-qtshadertools", pkgs)?.let { it to true }
        c == "WaylandClient" -> existing("qt6-qtwayland", pkgs)?.let { it to false }
        else -> existing("qt6-qt" + c.lowercase(), pkgs)?.let { it to false }
    }

    /** KF6 component → (package, build-only). */
    fun forKf(c: String, pkgs: Set<String>): Pair<String, Boolean>? {
        val l = c.lowercase()
        val build = c == "DocTools"
        return (existing("kf6-k$l", pkgs) ?: existing("kf6-$l", pkgs) ?: existing("kf6-" + l.replace("kirigami2", "kirigami"), pkgs))?.let { it to build }
    }
}
