package io.github.harryl0l.llamachat.engine

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class TermuxLintTest {
    private fun list(name: String) = File("src/main/assets/termux/$name").readLines().map { it.trim() }.filter { it.isNotEmpty() }.toSet()
    private val lists = TermuxLint.Lists(list("packages.txt"), list("variables.txt"), list("steps.txt"), list("licenses.txt"), list("functions.txt"))

    @Test fun officialHtopRecipeIsClean() {
        val text = javaClass.getResource("/htop_build.sh")!!.readText()
        assertEquals(emptyList<String>(), TermuxLint.lint(text, lists))
    }

    @Test fun typicalModelMistakes() {
        val bad = """
            TERMUX_PKG_HOMEPAGE=https://htop.dev/
            TERMUX_PKG_DESCRIPTION="Interactive process viewer"
            TERMUX_PKG_LICENSE="GPLv2"
            TERMUX_PKG_MAINTAINER="Your Name"
            TERMUX_PKG_VERSION="v3.5.3"
            TERMUX_PKG_SRCURL=https://github.com/htop-dev/htop/archive/3.5.3.tar.gz
            TERMUX_PKG_SHA256=abc
            TERMUX_PKG_DEPENDS="ncursesw, libandroid-support (>= 1)"
            TERMUX_PKG_CONFIGURE_OPTS="--enable-unicode"
            TERMUX_PKG_RM_AFTER_INSTALL="bin/htop"
            termux_step_configre() {
              ./configure
            }
            build() { make; }
        """.trimIndent()
        val p = TermuxLint.lint(bad, lists)
        fun has(s: String) = assertTrue("expected \"$s\" in:\n" + p.joinToString("\n"), p.any { s in it })
        has("license \"GPLv2\"")
        has("MAINTAINER")
        has("no \"v\" prefix")
        has("version written out")
        has("64 hex digits")
        has("\"ncursesw\" is not a Termux package")
        has("TERMUX_PKG_CONFIGURE_OPTS is not a variable")
        has("TERMUX_PKG_EXTRA_CONFIGURE_ARGS")
        has("termux_step_configre() is not a Termux build step")
        has("build() isn't a Termux build step")
        has("removes \"bin/htop\"")
        assertTrue(p.none { "libandroid-support" in it && "not a Termux package" in it })
    }

    @Test fun missingFieldsAndTodoChecksum() {
        val p = TermuxLint.lint("TERMUX_PKG_VERSION=1.0\nTERMUX_PKG_SHA256=TODO\n", lists)
        assertTrue(p.any { it == "error: missing TERMUX_PKG_SRCURL." })
        assertTrue(p.any { it.startsWith("note:") && "SHA256" in it })
    }

    @Test fun genericScriptIsNotARecipe() {
        val p = TermuxLint.lint("#!/bin/bash\npkg_name=htop\nbuild() {\n  make\n}\n", lists)
        assertEquals(1, p.size)
        assertTrue(p[0].startsWith("error: this is not a termux-packages recipe"))
    }

    @Test fun buildStepsThatRedoTheDefaults() {
        // what a small model wrote for htop (passed the first version of the checks)
        val p = TermuxLint.lint(javaClass.getResource("/mellum_htop_build.sh")!!.readText(), lists)
        fun has(s: String) = assertTrue("expected \"$s\" in:\n" + p.joinToString("\n"), p.any { s in it })
        has("termux_step_pre_configure() runs ./configure")
        has("termux_step_make() only runs make")
        has("termux_step_make_install() only runs make install")
        has("\$PKG_PREFIX isn't set")
        has("use \$TERMUX_PREFIX (not \$PREFIX)")
        has("GitHub /archive/ URL")
        has("no #! line")
    }

    @Test fun madeUpChecksums() {
        assertTrue(TermuxLint.looksMadeUp("d2a8c3e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0e0"))
        assertTrue(TermuxLint.looksMadeUp("1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef"))
        assertTrue(TermuxLint.looksMadeUp("a".repeat(64)))
        assertTrue(TermuxLint.looksMadeUp("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b9317a53f20cd89d71e53"))
        assertTrue(!TermuxLint.looksMadeUp("a8b164386494cb85bb255a415a3f5f80afe7a0c4491da5d113b3a0f951087e65"))
    }

    @Test fun exportedVariablesAreStillRead() {
        val p = TermuxLint.lint("export TERMUX_PKG_VERSION=2.3.2\nexport TERMUX_PKG_LICENSE=\"GPL-3.0\"\ntermux_step_install() {\n  :\n}\n", lists)
        assertTrue(p.joinToString("\n"), p.any { "don't export" in it })
        assertTrue(p.none { "not a termux-packages recipe" in it })
        assertTrue(p.any { "termux_step_install() is not a Termux build step" in it })
    }

    @Test fun emptyInstallStepAndTopLevelCode() {
        val text = "#!/bin/sh\nset -e\n. \"${'$'}{PREFIX}/share/termux-build-framework\"\nTERMUX_PKG_VERSION=1\ntermux_step_make_install() {\n    :\n}\n"
        val p = TermuxLint.lint(text, lists)
        fun has(s: String) = assertTrue("expected \"$s\" in:\n" + p.joinToString("\n"), p.any { s in it })
        has("termux_step_make_install() is empty")
        has("recipes don't load other files")
        has("remove \"set -e\"")
        has("no TERMUX_PKG_DEPENDS")
    }

    @Test fun whitespaceRulesOfLintPackages() {
        val text = "TERMUX_PKG_VERSION=1\ntermux_step_pre_configure() {\n    ./autogen.sh \n}\n\n"
        val p = TermuxLint.lintWhitespace(text)
        assertTrue(p.joinToString("\n"), p.any { "use tabs" in it } && p.any { "trailing" in it } && p.any { "blank lines at the end" in it })
        val fixed = TermuxLint.formatWhitespace(text)
        assertEquals("TERMUX_PKG_VERSION=1\ntermux_step_pre_configure() {\n\t./autogen.sh\n}\n", fixed)
        assertEquals(emptyList<String>(), TermuxLint.lintWhitespace(fixed))
    }

    @Test fun officialLicenseNames() {
        val base = javaClass.getResource("/htop_build.sh")!!.readText()
        assertTrue(TermuxLint.lint(base.replace("\"GPL-2.0\"", "\"GPL-2\""), lists).any { "license \"GPL-2\"" in it })
        assertEquals(emptyList<String>(), TermuxLint.lint(base.replace("\"GPL-2.0\"", "\"custom\""), lists))
    }

    @Test fun buildSystemFunctionsAndToolchains() {
        val text = "TERMUX_PKG_VERSION=1\ntermux_step_make() {\n\ttermux_setup_go\n\tgo build\n\tcargo build --release\n\ttermux_setup_rust\n}\n"
        val p = TermuxLint.lint(text, lists)
        fun has(s: String) = assertTrue("expected \"$s\" in:\n" + p.joinToString("\n"), p.any { s in it })
        has("termux_setup_go isn't a function of the Termux build system. Did you mean: termux_setup_golang")
        has("runs go build but never calls termux_setup_golang")
        assertTrue(p.none { "termux_setup_rust" in it && "never calls" in it })
    }

    @Test fun unpackingTheSourceByHand() {
        val p = TermuxLint.lint("TERMUX_PKG_VERSION=1\ntermux_step_make() {\n\ttar -xf v${'$'}{TERMUX_PKG_VERSION}.tar.gz\n\tmake\n}\n", lists)
        assertTrue(p.joinToString("\n"), p.any { "downloads or unpacks the source itself" in it })
    }

    @Test fun recipeMatchesTheRequest() {
        val req = "Create a Termux build.sh for tree 2.3.2 (https://gitlab.com/OldManProgrammer/unix-tree) in the workspace and check it."
        val wrong = "TERMUX_PKG_HOMEPAGE=\"https://github.com/brazoschi/tree\"\nTERMUX_PKG_VERSION=2.3.1\n" +
            "TERMUX_PKG_SRCURL=\"https://github.com/brazoschi/tree/archive/${'$'}{TERMUX_PKG_VERSION}.tar.gz\"\n"
        val p = TermuxLint.lintRequest(wrong, req)
        assertTrue(p.joinToString("\n"), p.any { "gitlab.com/OldManProgrammer/unix-tree" in it } && p.any { "version 2.3.2" in it })
        val right = "TERMUX_PKG_HOMEPAGE=https://gitlab.com/OldManProgrammer/unix-tree\nTERMUX_PKG_VERSION=\"2.3.2\"\n"
        assertEquals(emptyList<String>(), TermuxLint.lintRequest(right, req))
        assertEquals(emptyList<String>(), TermuxLint.lintRequest(javaClass.getResource("/htop_build.sh")!!.readText(),
            "Create a Termux build.sh for htop 3.5.3 (https://github.com/htop-dev/htop) in the workspace and check it."))
    }
}
