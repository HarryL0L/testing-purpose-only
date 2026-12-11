package io.github.harryl0l.llamachat.engine

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Finding the shell script in a model's reply, for the ShellCheck fix loop. */
class CodeToolsTest {
    @Test
    fun fencedBashBlock() {
        val reply = "Here you go:\n```bash\n#!/bin/bash\nset -e\necho hi\n```\nRun it with bash."
        assertEquals("#!/bin/bash\nset -e\necho hi\n", CodeTools.extractShell(reply))
    }

    @Test
    fun unmarkedFenceWithTermuxRecipe() {
        val reply = "```\nTERMUX_PKG_HOMEPAGE=https://htop.dev/\nTERMUX_PKG_VERSION=3.5.3\nTERMUX_PKG_SHA256=TODO\n```"
        val s = CodeTools.extractShell(reply)!!
        assertTrue(s.startsWith("TERMUX_PKG_HOMEPAGE"))
        assertEquals("build.sh", CodeTools.fileNameFor(s))
    }

    @Test
    fun bareRecipeWithoutFence() {
        val reply = "TERMUX_PKG_HOMEPAGE=https://htop.dev/\nTERMUX_PKG_VERSION=3.5.3\nTERMUX_PKG_SHA256=TODO\n"
        assertTrue(CodeTools.extractShell(reply)!!.startsWith("TERMUX_PKG_HOMEPAGE"))
    }

    @Test
    fun thinkingIsIgnoredAndLongestShellBlockWins() {
        val reply = "<think>```bash\nrm -rf x\necho a\necho b\n```</think>" +
            "Short:\n```sh\nls\n```\nFull:\n```sh\n#!/bin/sh\necho one\necho two\necho three\n```"
        assertEquals("#!/bin/sh\necho one\necho two\necho three\n", CodeTools.extractShell(reply))
        assertEquals("script.sh", CodeTools.fileNameFor(CodeTools.extractShell(reply)!!))
    }

    @Test
    fun runBlockIsTheCommand() {
        val reply = "Let me check the file.\n```run\nshellcheck -s bash build.sh\n```\n"
        assertEquals("shellcheck -s bash build.sh", CodeTools.extractCommand(reply))
        assertNull(CodeTools.extractCommand("```bash\necho not a run block\necho x\necho y\n```"))
        // a command inside the model's thinking is not a request
        assertNull(CodeTools.extractCommand("<think>```run\nrm -rf x\n```</think>Done."))
        // a run block isn't treated as a script to ShellCheck
        assertNull(CodeTools.extractShell("```run\nls\ncat a\ncat b\n```"))
    }

    @Test
    fun fileBlocks() {
        val reply = "```file build.sh\nTERMUX_PKG_VERSION=1\n```\nand\n```file: src/main.sh\necho hi\n```"
        assertEquals(listOf("build.sh" to "TERMUX_PKG_VERSION=1\n", "src/main.sh" to "echo hi\n"), CodeTools.extractFiles(reply))
    }

    @Test
    fun outsideTheWorkspace() {
        listOf("ls", "cat build.sh", "shellcheck build.sh 2>/dev/null", "ls ~", "sh -n script.sh", "ls /system/bin")
            .forEach { assertTrue("should be inside: $it", !CodeTools.touchesOutside(it)) }
        listOf("rm -rf ../models", "cat /data/data/x", "ls /sdcard", "cd ..", "cp a /storage/emulated/0/")
            .forEach { assertTrue("should warn: $it", CodeTools.touchesOutside(it)) }
    }

    @Test
    fun oneLinersAndOtherLanguagesAreLeftAlone() {
        assertNull(CodeTools.extractShell("Run:\n```bash\nls -l\n```"))
        assertNull(CodeTools.extractShell("```python\nimport os\nprint(1)\nprint(2)\n```"))
        assertNull(CodeTools.extractShell("No code here, just text."))
    }

    @Test fun splitFileBlock() {
        val reply = "```file htop/build.sh```\n\n```sh\nTERMUX_PKG_VERSION=1\nTERMUX_PKG_LICENSE=MIT\nx=1\n```\n\nDone."
        assertEquals(listOf("htop/build.sh" to "TERMUX_PKG_VERSION=1\nTERMUX_PKG_LICENSE=MIT\nx=1\n"), CodeTools.extractFiles(reply))
    }
}
