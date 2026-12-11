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
    fun oneLinersAndOtherLanguagesAreLeftAlone() {
        assertNull(CodeTools.extractShell("Run:\n```bash\nls -l\n```"))
        assertNull(CodeTools.extractShell("```python\nimport os\nprint(1)\nprint(2)\n```"))
        assertNull(CodeTools.extractShell("No code here, just text."))
    }
}
