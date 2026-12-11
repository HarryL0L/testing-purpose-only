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
    val workspace: File = File(context.filesDir, "workspace").apply { mkdirs() }
    private val tmp: File = File(context.cacheDir, "workspace-tmp").apply { mkdirs() }
    private val shellcheck: File = File(context.applicationInfo.nativeLibraryDir, "libshellcheck.so")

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

    /** Saves [code] in the workspace as [name] and returns the file. */
    suspend fun save(name: String, code: String): File = withContext(Dispatchers.IO) {
        File(workspace, name).apply { writeText(code) }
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
        if ("TERMUX_PKG_" in text) args += listOf("-e", "SC2034")
        args += file.name
        exec(args, "shellcheck ${file.name}", 30)
    }

    /**
     * A command typed in the terminal: Android's shell in the workspace folder, with `shellcheck`
     * available as a command. No input (not interactive), 60 s limit.
     */
    suspend fun run(command: String): ToolResult = withContext(Dispatchers.IO) {
        val prelude = if (available) "shellcheck() { '${shellcheck.absolutePath}' \"\$@\"; }; " else ""
        exec(listOf("/system/bin/sh", "-c", prelude + command), command, 60)
    }

    companion object {
        private val FENCE = Regex("```([A-Za-z0-9_+-]*)[^\\n]*\\n(.*?)```", RegexOption.DOT_MATCHES_ALL)
        private val SHELL_LANGS = setOf("bash", "sh", "shell", "zsh", "ksh", "console-script")

        /**
         * The shell script in a reply, or null: the longest fenced block marked as shell (or
         * unmarked but starting with #!/…sh or holding a Termux recipe); a reply that is a bare recipe
         * counts too. Tiny snippets (one-liners) are left alone.
         */
        fun extractShell(reply: String): String? {
            val text = reply.replace(Regex("(?s)<think>.*?</think>"), "")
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

        /** The workspace file name for a script. */
        fun fileNameFor(script: String): String = if ("TERMUX_PKG_" in script) "build.sh" else "script.sh"
    }
}
