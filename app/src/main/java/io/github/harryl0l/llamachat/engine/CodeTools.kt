package io.github.harryl0l.llamachat.engine

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File
import java.util.concurrent.TimeUnit

/** What a tool run printed. */
class ToolResult(val command: String, val exitCode: Int, val output: String, val timedOut: Boolean = false) {
    val ok: Boolean get() = exitCode == 0 && !timedOut
}

/**
 * Developer tools that run on the phone, inside the app's private workspace folder:
 * ShellCheck (bundled as libshellcheck.so, see the fetchShellcheck task in app/build.gradle.kts) and
 * Android's own shell (/system/bin/sh with its toybox commands) for the terminal.
 *
 * Programs can only be run from the app's native library folder (Android doesn't allow running
 * files from app storage), which is why ShellCheck is packaged like a native library.
 */
class CodeTools(context: Context) {
    /** offline termux-packages recipes, docs and the linter's lists */
    val termux = TermuxData(context)
    val workspace: File = File(context.filesDir, "workspace").apply { mkdirs() }
    private val tmp: File = File(context.cacheDir, "workspace-tmp").apply { mkdirs() }
    private val shellcheck: File = File(context.applicationInfo.nativeLibraryDir, "libshellcheck.so")

    /** The user's latest message: recipes are checked against the project URL and version it names. */
    @Volatile var request: String = ""

    /** Facts from the last uploaded source archive: recipes are corrected to match them. */
    @Volatile var facts: ProjectFacts? = null
    /** what [fixRecipe] changed in each file, shown with its check */
    private val fixes = java.util.concurrent.ConcurrentHashMap<String, List<String>>()

    private fun fixRecipe(name: String, text: String): String {
        // the upload's facts are for the recipe itself, not for other files the model writes
        val (fixed, done) = TermuxLint.autofix(text, facts.takeIf { name.substringAfterLast('/') == "build.sh" })
        fixes[name] = done
        return fixed
    }

    /** An uploaded file, saved (and for source archives unpacked and read) in the workspace. */
    class Upload(val name: String, val path: String, val size: Long, val summary: String, val facts: ProjectFacts?, val similar: Pair<String, String>?, val text: String?)

    /**
     * Saves a file the user picked in the workspace (uploads/NAME). A source archive is unpacked into
     * src/ and read by [ProjectScanner]; a text file is kept for the prompt; anything else is
     * described by size and checksum.
     */
    suspend fun importUpload(input: java.io.InputStream, displayName: String): Upload = withContext(Dispatchers.IO) {
        val name = displayName.substringAfterLast('/').replace(Regex("""[^\w.+-]"""), "_").ifEmpty { "upload" }
        val dir = File(workspace, "uploads").apply { mkdirs() }
        val file = File(dir, name)
        var size = 0L
        // copied and hashed in one pass: the file isn't read a second time for its SHA-256
        val md = java.security.MessageDigest.getInstance("SHA-256")
        input.use { i -> file.outputStream().use { o ->
            val buf = ByteArray(1 shl 16)
            while (true) {
                val n = i.read(buf)
                if (n < 0) break
                size += n
                if (size > 1L shl 30) throw java.io.IOException("$name is over 1 GB")
                o.write(buf, 0, n)
                md.update(buf, 0, n)
            }
        } }
        val sha = md.digest().joinToString("") { "%02x".format(it) }
        if (SourceArchive.isArchive(name)) {
            val rel = "src/" + SourceArchive.baseName(name)
            val dest = File(workspace, rel)
            // the same archive again (a retry): its unpacked tree is reused, not decompressed again
            val mark = File(dir, "$name.unpacked")
            val known = mark.takeIf { it.isFile }?.readLines()
            val r = if (known != null && known.size == 2 && known[0] == sha && dest.isDirectory) {
                SourceArchive.Result(known[1].toIntOrNull() ?: 0, 0, 0, false)
            } else {
                mark.delete()
                dest.deleteRecursively()
                SourceArchive.extract(file, dest).also { if (!it.truncated) mark.writeText("$sha\n${it.files}") }
            }
            val root = ProjectScanner.projectRoot(dest)
            val ready = termux.ensure()
            val f = ProjectScanner.scan(root, name, sha, "", if (ready) termux.lists else null, root.relativeTo(workspace).path)
            val similar = if (ready) runCatching { RecipeFinder.find(termux.dir, f) }.getOrNull() else null
            facts = f
            val summary = "${r.files} files unpacked in ${root.relativeTo(workspace).path}" + (if (r.truncated) " (stopped at the size limit)" else "") +
                " · ${f.buildSystem} · ${f.licenses.joinToString(", ").ifEmpty { "license not found" }}" +
                (if (f.depends.isNotEmpty()) " · needs ${f.depends.joinToString(", ")}" else "") +
                (f.repo?.let { " · from ${it.substringAfter("://")}" } ?: "")
            return@withContext Upload(name, "uploads/$name", size, summary, f, similar, null)
        }
        val head = file.inputStream().use { it.readNBytes(200_000) }
        val isText = head.isNotEmpty() && head.count { it == 0.toByte() } == 0 &&
            runCatching { Charsets.UTF_8.newDecoder().decode(java.nio.ByteBuffer.wrap(head, 0, minOf(head.size, 4096))) }.isSuccess
        if (isText) {
            val text = String(head, Charsets.UTF_8)
            Upload(name, "uploads/$name", size, "${text.lines().size} lines", null, null, text)
        } else Upload(name, "uploads/$name", size, "binary, $size bytes, SHA-256 $sha", null, null, null)
    }

    /**
     * What the model reads about [u] with the user's message [request]: the facts and a draft recipe
     * for a source archive (also saved as build.sh, with the download URL if the message gives one),
     * or the file's text.
     */
    suspend fun uploadPrompt(u: Upload, request: String): String = withContext(Dispatchers.IO) {
        val f0 = u.facts
        if (f0 != null) {
            val f = if (f0.srcUrl == null) f0.copy(srcUrl = ProjectScanner.urlFor(f0.archive, f0.version, request)) else f0
            facts = f
            val draft = File(workspace, "build.sh")
            val text = TermuxLint.formatWhitespace(f.draftRecipe())
            if (!draft.exists() || draft.readText().contains("TERMUX_PKG_")) draft.writeText(text)
            // the draft checked first: a clean one only needs the model's confirmation, not a rewrite
            val problems = if (termux.ensure()) TermuxLint.lint(text, termux.lists) + TermuxLint.lintRequest(text, request) + TermuxLint.lintFacts(text, f) else null
            return@withContext f.promptText(u.similar, problems)
        }
        val t = u.text
        if (t != null) {
            val shown = if (t.length > 8000) t.take(8000) + "\n… (first 8000 characters; the whole file is ${u.path} in the workspace)" else t
            return@withContext "The user uploaded ${u.name} (saved in the workspace as ${u.path}):\n```\n$shown\n```"
        }
        "The user uploaded ${u.name} (saved in the workspace as ${u.path}; ${u.summary})."
    }

    /**
     * After the last fix round: when the model's build.sh for an uploaded project still has errors
     * but the app's own draft has none, build.sh goes back to the draft and the model's version is
     * kept as build.model.sh. Returns what was done, or null.
     */
    suspend fun restoreDraft(): String? = withContext(Dispatchers.IO) {
        val f = facts ?: return@withContext null
        val recipe = File(workspace, "build.sh")
        if (!recipe.isFile || !termux.ensure()) return@withContext null
        val mine = recipe.readText()
        val draft = TermuxLint.betterDraft(mine, f, termux.lists) ?: return@withContext null
        File(workspace, "build.model.sh").writeText(mine)
        recipe.writeText(draft)
        "build.sh still had errors, so it is now the app's draft (from the scan of the upload, no errors); " +
            "the model's version is saved as build.model.sh."
    }

    /** ShellCheck is in this build (arm64 only). */
    val available: Boolean get() = shellcheck.canExecute()

    private fun exec(command: List<String>, shown: String, timeoutSec: Long, maxChars: Int = 12_000): ToolResult {
        val pb = ProcessBuilder(command).directory(workspace).redirectErrorStream(true)
        pb.environment().apply {
            put("HOME", workspace.absolutePath)
            put("TMPDIR", tmp.absolutePath)
            put("PATH", "/system/bin")
        }
        val p = try {
            pb.start()
        } catch (e: Exception) {
            return ToolResult(shown, -1, "Couldn't start: ${e.message}")
        }
        p.outputStream.close() // no input: commands that wait for the keyboard end instead of hanging
        val out = StringBuilder()
        val reader = Thread {
            p.inputStream.bufferedReader().use { r ->
                val buf = CharArray(4096)
                while (true) {
                    val n = r.read(buf)
                    if (n < 0) break
                    if (out.length < maxChars) out.append(buf, 0, minOf(n, maxChars - out.length))
                }
            }
        }.apply { start() }
        val done = p.waitFor(timeoutSec, TimeUnit.SECONDS)
        if (!done) p.destroyForcibly()
        reader.join(2000)
        var text = out.toString()
        if (text.length >= maxChars) text += "\n… (output cut at $maxChars characters)"
        return ToolResult(shown, if (done) p.exitValue() else -1, text.trimEnd(), timedOut = !done)
    }

    /**
     * Writes a file the model created (a ```file block) inside the workspace: [path] must be relative
     * and stay inside it. Returns the file, or null when the path is rejected.
     */
    suspend fun writeFile(path: String, content: String): File? = withContext(Dispatchers.IO) {
        val clean = path.trim().trim('`', '"', '\'')
        if (clean.isEmpty() || clean.startsWith("/") || clean.split('/').any { it == ".." }) return@withContext null
        val f = File(workspace, clean).canonicalFile
        if (!f.path.startsWith(workspace.canonicalPath + File.separator)) return@withContext null
        f.parentFile?.mkdirs()
        f.writeText(if (isRecipe(f.name, content)) fixRecipe(f.name, content) else content)
        f
    }

    /** Saves [code] in the workspace as [name] and returns the file. */
    suspend fun save(name: String, code: String): File = withContext(Dispatchers.IO) {
        File(workspace, name).apply { writeText(if (isRecipe(name, code)) fixRecipe(name, code) else code) }
    }

    /**
     * ShellCheck on a workspace file: errors and warnings only (style notes would make the model
     * churn), as bash when the file has no #! line. Termux recipes (TERMUX_PKG_* variables, read
     * by the build system) don't get "variable appears unused" (SC2034).
     */
    suspend fun shellcheck(file: File): ToolResult = withContext(Dispatchers.IO) {
        if (!available) return@withContext ToolResult("shellcheck ${file.name}", -1, "ShellCheck isn't available in this build.")
        val text = runCatching { file.readText() }.getOrDefault("")
        val args = mutableListOf(shellcheck.absolutePath, "-S", "warning", "-f", "gcc")
        if (!text.startsWith("#!")) args += listOf("-s", "bash")
        if (isRecipe(file.name, text)) args += listOf("-e", "SC2034")
        args += file.name
        exec(args, "shellcheck ${file.name}", 30)
    }

    /**
     * The checks for a script the model wrote: ShellCheck, plus [TermuxLint] for a Termux recipe.
     * exitCode 0 = nothing to fix (notes, like a checksum still to fill in, may still be shown).
     */
    suspend fun check(file: File): ToolResult = withContext(Dispatchers.IO) {
        val sc = shellcheck(file)
        val text = runCatching { file.readText() }.getOrDefault("")
        if (!isRecipe(file.name, text)) return@withContext sc
        if (file.name != "build.sh" && "TERMUX_PKG_" !in text) {
            // build steps split off into another file: the build system only reads build.sh
            return@withContext ToolResult("shellcheck ${file.name}", 1, listOf(sc.output,
                "${file.name}: error: this file defines termux_step_* steps, but the build system only reads build.sh. " +
                    "Put the steps in build.sh (one recipe file) and reply with the complete build.sh.").filter { it.isNotBlank() }.joinToString("\n"))
        }
        val lint = lint(file.name)
        val scProblems = sc.output.isNotBlank() || !sc.ok
        // one short line: the model needs to know its values were replaced, not every detail
        val fixed = fixes[file.name].orEmpty().takeIf { it.isNotEmpty() }?.let { list ->
            "${file.name}: the app fixed: " + list.joinToString("; ") { it.substringBefore(" from the").substringBefore(":").take(60) }.take(300)
        } ?: ""
        val output = listOf(fixed, sc.output, lint.output).filter { it.isNotBlank() }.joinToString("\n")
        ToolResult("shellcheck ${file.name}; termux_lint ${file.name}", if (scProblems || !lint.ok) 1 else 0, output, sc.timedOut)
    }

    /** [TermuxLint] on a workspace file, as `termux_lint NAME` prints it. */
    suspend fun lint(name: String): ToolResult = withContext(Dispatchers.IO) {
        val shown = "termux_lint $name"
        val f = File(workspace, name).canonicalFile
        if (!f.path.startsWith(workspace.canonicalPath + File.separator) || !f.isFile) {
            return@withContext ToolResult(shown, 2, "termux_lint: $name: no such file in the workspace")
        }
        val problems = runCatching { f.readText().let { TermuxLint.lint(it, termux.lists) + TermuxLint.lintRequest(it, request) + TermuxLint.lintFacts(it, facts) } }
            .getOrElse { return@withContext ToolResult(shown, 2, "termux_lint: couldn't read the Termux data (${it.message})") }
        val fix = problems.count { !it.startsWith("note:") }
        ToolResult(shown, if (fix > 0) 1 else 0, problems.joinToString("\n") { "${f.name}: $it" })
    }

    /**
     * A command typed in the terminal (or asked for by the model): Android's shell in the workspace
     * folder, with `shellcheck` and the Termux helpers (recipe, search_recipes, termux_docs) defined
     * as shell functions. `termux_lint FILE` on its own runs [lint]. No input, 60 s limit.
     */
    /** the user turned web access on (Settings); the internet tools answer only then */
    @Volatile var webEnabled = false
    @Volatile var searxng = ""
    val web = WebTools({ searxng }, names = { runCatching { termux.lists.packages }.getOrDefault(emptySet()) })

    suspend fun run(command: String): ToolResult = withContext(Dispatchers.IO) {
        LINT_CMD.matchEntire(command.trim())?.let { return@withContext lint(it.groupValues[1].trim('"', '\'')) }
        if (WebTools.isWebCommand(command)) {
            if (webEnabled) termux.ensure() // the offline package names, for "did you mean"
            return@withContext if (webEnabled) web.run(command)
            else ToolResult(command, 2, "Web access is off (the user can turn it on in Settings). Answer from what you know and say it may be out of date.")
        }
        val data = termux.ensure()
        val prelude = buildString {
            if (available) append("shellcheck() { '${shellcheck.absolutePath}' \"\$@\"; }\n")
            if (data) append("_td='${termux.dir.absolutePath}'\n").append(HELPERS)
            append("termux_lint() { echo 'termux_lint: run it as a command on its own (termux_lint build.sh)'; return 2; }\n")
            for (w in listOf("termux_pkg", "web_search", "web_open")) {
                append("$w() { echo '$w: write it alone, on one line, in its own run block'; return 2; }\n")
            }
        }
        exec(listOf("/system/bin/sh", "-c", prelude + command), command, 60)
    }

    companion object {
        private val LINT_CMD = Regex("termux_lint[ \\t]+([^\\s;&|]+)")

        /** Shell functions over the unpacked Termux data ($_td), for Android's mksh and toybox. */
        private val HELPERS = """
            recipe() {
              [ -n "$1" ] || { echo 'usage: recipe NAME (a Termux package, e.g. recipe htop)'; return 2; }
              for _d in packages x11-packages root-packages; do
                if [ -f "${'$'}_td/${'$'}_d/$1/build.sh" ]; then
                  echo "# ${'$'}_d/$1/build.sh"; cat "${'$'}_td/${'$'}_d/$1/build.sh"
                  for _s in "${'$'}_td/${'$'}_d/$1"/*.subpackage.sh; do
                    [ -f "${'$'}_s" ] && { echo; echo "# ${'$'}{_s#${'$'}_td/}"; cat "${'$'}_s"; }
                  done
                  return 0
                fi
              done
              echo "No Termux package named $1. Try: search_recipes $1"; return 1
            }
            search_recipes() {
              [ -n "$1" ] || { echo 'usage: search_recipes WORD (package names, then recipes that mention it)'; return 2; }
              echo "# packages named like $1:"
              ls "${'$'}_td/packages" "${'$'}_td/x11-packages" "${'$'}_td/root-packages" 2>/dev/null | grep -i -F -e "$1" | sort -u | head -n 20
              echo "# recipes that mention $1:"
              grep -r -l -i -F -e "$1" "${'$'}_td/packages" "${'$'}_td/x11-packages" "${'$'}_td/root-packages" 2>/dev/null |
                sed -e "s#^${'$'}_td/[^/]*/##" -e 's#/.*##' | sort -u | head -n 30
            }
            termux_docs() {
              if [ -z "$1" ]; then echo '# Termux packaging guides (termux_docs PAGE to read one, termux_docs WORD to search):'; ls "${'$'}_td/docs" | sed 's/\.md${'$'}//'; return 0; fi
              _f=${'$'}(ls "${'$'}_td/docs" | grep -i -F -e "$1" | head -n 1)
              if [ -n "${'$'}_f" ]; then head -c 6000 "${'$'}_td/docs/${'$'}_f"; echo; echo "(first 6000 characters; grep -n WORD ${'$'}_td/docs/${'$'}_f for more)"
              else grep -i -n -e "$1" "${'$'}_td/docs"/*.md | sed "s#^${'$'}_td/docs/##" | head -n 40; fi
            }
            termux_script() {
              if [ -z "$1" ]; then
                echo '# Termux build-system functions (termux_script NAME shows one; the defaults run when a recipe does not define the step):'
                grep -rhoE '^termux_[a-z0-9_]+\(\)' "${'$'}_td/scripts" | sed 's/()//' | sort -u | tr '\n' ' '; echo; return 0
              fi
              _f=${'$'}(grep -rlE "^$1\(\)" "${'$'}_td/scripts" | head -n 1)
              [ -n "${'$'}_f" ] || { echo "No build-system function named $1. Run termux_script to list them."; return 1; }
              echo "# ${'$'}{_f#${'$'}_td/}"; sed -n "/^$1()/,/^}/p" "${'$'}_f" | head -c 6000
            }
        """.trimIndent() + "\n"

        private val FENCE = Regex("```([A-Za-z0-9_+-]*)[^\\n]*\\n(.*?)```", RegexOption.DOT_MATCHES_ALL)
        private val SHELL_LANGS = setOf("bash", "sh", "shell", "zsh", "ksh", "console-script")

        /**
         * The shell script in a reply, or null: the longest fenced block marked as shell (or
         * unmarked but starting with #!/…sh or holding a Termux recipe); a reply that is a bare recipe
         * counts too. Tiny snippets (one-liners) are left alone.
         */
        fun extractShell(reply: String): String? {
            val text = normalize(reply)
            val blocks = FENCE.findAll(text).mapNotNull { m ->
                val lang = m.groupValues[1].lowercase()
                val body = m.groupValues[2]
                val shellish = lang in SHELL_LANGS ||
                    (lang.isEmpty() && (Regex("^#!.*\\b(ba|z|k)?sh\\b").containsMatchIn(body) || "TERMUX_PKG_" in body))
                body.takeIf { shellish }
            }.toList()
            val best = blocks.maxByOrNull { it.length }
                ?: text.trim().takeIf { it.startsWith("TERMUX_PKG_") || it.startsWith("#!") }
            return best?.trimEnd()?.takeIf { it.lines().size >= 3 }?.plus("\n")
        }

        // ```file NAME``` on its own line followed by a separate ```sh block: what small models often write
        private val SPLIT_FILE = Regex("```file[ :]+([^\\n`]+?)[ \\t]*```[ \\t]*\\n\\s*```[A-Za-z0-9_+-]*[ \\t]*\\n")

        /** The reply without its thinking, with split file blocks joined into one ```file block. */
        fun normalize(reply: String): String =
            reply.replace(Regex("(?s)<think>.*?</think>"), "").replace(SPLIT_FILE) { "```file " + it.groupValues[1].trim() + "\n" }

        private val RUN = Regex("```(?:run|terminal)[ \\t]*\\n(.*?)```", RegexOption.DOT_MATCHES_ALL)
        private val FILE = Regex("```file[ :]+([^\\n`]+)\\n(.*?)```", RegexOption.DOT_MATCHES_ALL)
        // an absolute path outside the harmless system ones, or "..": reaches beyond the workspace
        private val OUTSIDE = Regex("(^|[\\s'\"=<>|;&(])(\\.\\.(/|\\s|$)|/(?!system/|dev/null\\b|proc/self\\b)[A-Za-z])")

        /** The first command the model asked to run (a ```run block), or null. */
        fun extractCommand(reply: String): String? {
            val r = normalize(reply)
            RUN.find(r)?.groupValues?.get(1)?.trim()?.takeIf { it.isNotEmpty() }?.let { return it }
            // small models often write a web lookup bare, or in a plain code block: the user still approves it
            val bare = r.trim().trim('`').trim()
            if (WebTools.isWebCommand(bare)) return bare
            // or alone in a plain code block with hardly any text around it; a reply with more blocks or more
            // text is an answer that shows commands (e.g. install steps), not a lookup request
            val blocks = ANY_BLOCK.findAll(r).toList()
            if (blocks.size != 1) return null
            val inside = blocks[0].groupValues[1].trim()
            val around = r.replace(blocks[0].value, "").trim()
            return inside.takeIf { WebTools.isWebCommand(it) && around.length <= 80 }
        }
        private val WEB_NAMES = listOf("termux_pkg", "web_search", "web_open")

        /**
         * A reply that is only the model asking for a lookup (the step before its answer): the chat shows
         * the lookup as one line instead. While [streaming], also a reply that is starting to be one.
         */
        fun isLookupReply(reply: String, streaming: Boolean): Boolean {
            val r = normalize(reply)
            val head = r.trim().trimStart('`').removePrefix("run").removePrefix("terminal").trimStart()
            if (streaming && head.length >= 3 && WEB_NAMES.any { it.startsWith(head) || head.startsWith(it) }) return true
            val c = extractCommand(r) ?: return false
            if (!WebTools.isWebCommand(c)) return false
            val rest = r.replace(c, "").replace(Regex("```(run|terminal)?"), "").replace("`", "").trim()
            return rest.length <= 80
        }

        /** the output of a lookup, as sent to the model ("$ termux_pkg …") */
        fun isLookupOutput(text: String): Boolean = WEB_NAMES.any { text.startsWith("$ $it") }

        private val ANY_BLOCK = Regex("```[A-Za-z]*[ \\t]*\\n(.*?)```", RegexOption.DOT_MATCHES_ALL)

        /** Files the model wrote (```file NAME blocks): (path, content). */
        fun extractFiles(reply: String): List<Pair<String, String>> =
            FILE.findAll(normalize(reply)).map { it.groupValues[1].trim() to it.groupValues[2] }.toList()

        /** Whether a command reaches outside the workspace folder (shown as a warning before running). */
        fun touchesOutside(command: String): Boolean = OUTSIDE.containsMatchIn(command)

        /** What the model is told when it may use the terminal (added to the system prompt). */
        /** The terminal tools, plus the internet ones when [web] is on. */
        fun toolsPrompt(web: Boolean): String =
            if (web) TOOLS_PROMPT.replace("There is no internet, no package manager", "There is no package manager") + " " + WebTools.PROMPT
            else TOOLS_PROMPT

        const val TOOLS_PROMPT =
            "You can use a terminal on this phone. To run a command, write it in a block that starts with ```run " +
                "and then stop: the user approves it and the output comes back to you. Use one command (or a short " +
                "script) per block. To create or replace a file, write a block that starts with ```file NAME (a relative " +
                "path) containing the whole file. Commands run in a private workspace folder with Android's shell (sh, " +
                "ls, cat, grep, sed, awk, find…) and shellcheck. There is no internet, no package manager, and no bash, " +
                "python or compilers. For Termux packages there are offline helpers: `recipe NAME` prints the real " +
                "termux-packages build.sh of a package, `search_recipes WORD` finds packages and recipes, `termux_docs` " +
                "lists the packaging guides (`termux_docs PAGE` reads one, `termux_docs WORD` searches them), " +
                "`termux_script NAME` shows a build-system function (e.g. termux_step_configure_cmake, termux_setup_rust) and " +
                "`termux_lint build.sh` checks a recipe (variables, steps, dependency names, license). When writing a " +
                "Termux build.sh, look at the recipe of a similar package first and copy its style. Use the terminal " +
                "only when it helps the task."

        /** A Termux recipe, or meant to be one (Termux names it build.sh): gets the Termux checks. */
        /** termux-packages recipes: build.sh, anything setting TERMUX_PKG_*, or defining termux_step_* steps (a recipe split off into another file) */
        fun isRecipe(name: String, text: String): Boolean = "TERMUX_PKG_" in text || name == "build.sh" ||
            Regex("""(?m)^termux_step_\w+\s*\(\)""").containsMatchIn(text)

        /** The workspace file name for a script. */
        fun fileNameFor(script: String): String = if ("TERMUX_PKG_" in script) "build.sh" else "script.sh"
    }
}
