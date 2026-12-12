package io.github.harryl0l.llamachat.engine

import org.apache.commons.compress.archivers.tar.TarArchiveEntry
import org.apache.commons.compress.archivers.tar.TarArchiveOutputStream
import org.apache.commons.compress.compressors.gzip.GzipCompressorOutputStream
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class ProjectScanTest {
    @get:Rule val tmp = TemporaryFolder()

    private fun list(name: String) = File("src/main/assets/termux/$name").readLines().map { it.trim() }.filter { it.isNotEmpty() }.toSet()
    private val lists by lazy { TermuxLint.Lists(list("packages.txt"), list("variables.txt"), list("steps.txt"), list("licenses.txt"), list("functions.txt")) }

    private val GPL2 = "                    GNU GENERAL PUBLIC LICENSE\n                       Version 2, June 1991\n\n" +
        "Copyright (C) 1989, 1991 Free Software Foundation, Inc.\n Everyone is permitted to copy... the GNU Lesser General Public License instead.\n"
    private val MIT = "MIT License\n\nPermission is hereby granted, free of charge, to any person obtaining a copy\n" +
        "of this software ... THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND\n"

    private fun tree(vararg files: Pair<String, String>): File {
        val root = tmp.newFolder()
        for ((p, t) in files) File(root, p).apply { parentFile!!.mkdirs(); writeText(t) }
        return root
    }

    private fun tarGz(name: String, top: String, vararg files: Pair<String, String>): File {
        val out = File(tmp.root, name)
        TarArchiveOutputStream(GzipCompressorOutputStream(out.outputStream())).use { tar ->
            for ((p, t) in files) {
                val bytes = t.toByteArray()
                tar.putArchiveEntry(TarArchiveEntry("$top/$p").apply { size = bytes.size.toLong() })
                tar.write(bytes); tar.closeArchiveEntry()
            }
            // an entry that tries to leave the folder must not be written
            val evil = "x".toByteArray()
            tar.putArchiveEntry(TarArchiveEntry("../../evil.txt").apply { size = evil.size.toLong() })
            tar.write(evil); tar.closeArchiveEntry()
        }
        return out
    }

    @Test fun unpacksAndScansACmakeProject() {
        val archive = tarGz("tickle-1.2.3.tar.gz", "tickle-1.2.3",
            "CMakeLists.txt" to """
                cmake_minimum_required(VERSION 3.16)
                project(tickle VERSION 1.2.3 LANGUAGES CXX HOMEPAGE_URL "https://example.org/tickle")
                find_package(PkgConfig REQUIRED)
                pkg_check_modules(NCURSES REQUIRED ncursesw)
                find_package(ZLIB REQUIRED)
                if(APPLE)
                  find_library(COCOA Cocoa)
                endif()
                find_package(PNG)
                option(WITH_SOUND "sound" OFF)
            """.trimIndent(),
            "COPYING" to GPL2,
            "src/main.cpp" to "// SPDX-License-Identifier: GPL-2.0-or-later\nint main() {}\n",
            "README.md" to "# tickle\n\nTickle is a tiny\nterminal clock.\n\n## Install\n",
        )
        val dest = File(tmp.root, "out")
        val r = SourceArchive.extract(archive, dest)
        assertEquals(4, r.files)
        assertFalse(File(tmp.root.parentFile, "evil.txt").exists())
        val root = ProjectScanner.projectRoot(dest)
        assertEquals("tickle-1.2.3", root.name)
        val f = ProjectScanner.scan(root, archive.name, SourceArchive.sha256(archive),
            "build https://example.org/dl/tickle-1.2.3.tar.gz please", lists, "src/tickle-1.2.3")
        assertEquals("tickle", f.name)
        assertEquals("1.2.3", f.version)
        assertEquals("cmake", f.buildSystem)
        assertEquals(listOf("GPL-2.0-or-later"), f.licenses)
        assertEquals("https://example.org/tickle", f.homepage)
        assertEquals("Tickle is a tiny terminal clock", f.description)
        assertEquals("https://example.org/dl/tickle-\${TERMUX_PKG_VERSION}.tar.gz", f.srcUrl)
        assertTrue(f.depends.toString(), f.depends.containsAll(listOf("libc++", "ncurses", "zlib")))
        assertFalse("PNG is optional", "libpng" in f.depends)
        assertTrue(f.optional.toString(), f.optional.any { "PNG" in it })
        assertFalse("Cocoa is Apple-only", f.depends.any { "ocoa" in it } || f.unmatched.any { "ocoa" in it })

        // the draft passes the linter except for what only the user can know
        val draft = f.draftRecipe()
        val errors = TermuxLint.lint(draft, lists).filter { it.startsWith("error") }
        assertTrue(errors.joinToString("\n"), errors.isEmpty())
        assertTrue(draft, "TERMUX_PKG_SHA256=${f.sha256}" in draft)
        assertTrue(f.promptText(null).contains("```file build.sh"))
    }

    @Test fun autotoolsOptionalLibsAndMissingConfigure() {
        val root = tree(
            "configure.ac" to """
                AC_INIT([zap], [0.9])
                PKG_CHECK_MODULES([NCURSES], [ncursesw])
                AC_ARG_ENABLE([sensors], AS_HELP_STRING([--enable-sensors]))
                if test "x${'$'}enable_sensors" = xyes; then
                  AC_CHECK_LIB([sensors], [sensors_init])
                fi
            """.trimIndent(),
            "Makefile.am" to "bin_PROGRAMS = zap\n",
            "LICENSE" to MIT,
        )
        val f = ProjectScanner.scan(root, "zap-0.9.tar.gz", null, "", lists, null)
        assertEquals("autotools-no-configure", f.buildSystem)
        assertEquals(listOf("MIT"), f.licenses)
        assertEquals(listOf("ncurses"), f.depends)
        assertTrue(f.optional.toString(), f.optional.any { "sensors" in it })
        assertTrue(f.draftRecipe(), Regex("""autoreconf|autogen""").containsMatchIn(f.draftRecipe()))
    }

    @Test fun cargoProject() {
        val root = tree(
            "Cargo.toml" to "[package]\nname = \"blip\"\nversion = \"0.4.1\"\ndescription = \"Blips in the terminal\"\nlicense = \"MIT OR Apache-2.0\"\nrepository = \"https://github.com/someone/blip\"\n",
            "src/main.rs" to "fn main() {}\n",
        )
        val f = ProjectScanner.scan(root, "blip-0.4.1.tar.gz", null, "", lists, null)
        assertEquals("cargo", f.buildSystem)
        assertEquals("Blips in the terminal", f.description)
        assertEquals("https://github.com/someone/blip", f.homepage)
        assertEquals(listOf("MIT", "Apache-2.0"), f.licenses)
        val draft = f.draftRecipe()
        assertTrue(draft, "termux_setup_rust" in draft && "CARGO_TARGET_NAME" in draft)
        assertTrue(TermuxLint.lint(draft, lists).filter { it.startsWith("error") }.joinToString("\n").let { it.isEmpty() || "SHA256" in it })
    }

    private fun facts() = ProjectFacts(
        name = "tickle", version = "1.2.3", archive = "tickle-1.2.3.tar.gz", sha256 = "20f759a1625250532102c726b8477079a46255459abf22831d96337df61f8baa",
        srcUrl = "https://example.org/dl/tickle-\${TERMUX_PKG_VERSION}.tar.gz", homepage = "https://example.org/tickle",
        description = "A clock", licenses = listOf("GPL-2.0-or-later"), licenseSource = "COPYING", buildSystem = "cmake",
        depends = listOf("libc++", "ncurses"), buildDepends = emptyList(), optional = emptyList(), unmatched = emptyList(),
        options = emptyList(), notes = emptyList(), sourceDir = null,
    )

    @Test fun autofixUsesTheScanAndConventions() {
        val model = """
            #!/bin/bash
            set -e
            export TERMUX_PKG_HOMEPAGE=https://example.org/tickle
            TERMUX_PKG_DESCRIPTION="A clock"
            TERMUX_PKG_LICENSE="MIT"
            TERMUX_PKG_MAINTAINER="Your Name"
            TERMUX_PKG_VERSION=1.2.0
            TERMUX_PKG_SRCURL=https://example.org/dl/tickle-1.2.0.tar.gz
            TERMUX_PKG_SHA256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef
            TERMUX_PKG_DEPENDS="ncurses"
            TERMUX_PKG_EXTRA_CONFIGURE_ARGS="-DCMAKE_INSTALL_PREFIX=${'$'}TERMUX_PREFIX -DWITH_SOUND=OFF"
        """.trimIndent() + "\n"
        val (fixed, done) = TermuxLint.autofix(model, facts())
        assertFalse(fixed, fixed.startsWith("#!") || "set -e" in fixed || "export " in fixed)
        assertTrue(fixed, "TERMUX_PKG_MAINTAINER=\"@termux\"" in fixed)
        assertTrue(fixed, "TERMUX_PKG_VERSION=\"1.2.3\"" in fixed || "TERMUX_PKG_VERSION=1.2.3" in fixed)
        assertTrue(fixed, "TERMUX_PKG_SHA256=20f759a1625250532102c726b8477079a46255459abf22831d96337df61f8baa" in fixed)
        assertTrue(fixed, "TERMUX_PKG_LICENSE=\"GPL-2.0-or-later\"" in fixed)
        assertTrue(fixed, "tickle-\${TERMUX_PKG_VERSION}.tar.gz" in fixed)
        assertTrue(fixed, "TERMUX_PKG_DEPENDS=\"ncurses, libc++\"" in fixed)
        assertTrue(fixed, "TERMUX_PKG_EXTRA_CONFIGURE_ARGS=\"-DWITH_SOUND=OFF\"" in fixed)
        assertTrue(done.toString(), done.size >= 8)
        // already right: nothing to do
        assertEquals(emptyList<String>(), TermuxLint.autofix(fixed, facts()).second)
    }

    @Test fun autofixRestoresWhatTheModelLeftOut() {
        val f = facts().copy(buildSystem = "make", makeArgs = "PREFIX=\$TERMUX_PREFIX CC=\$CC")
        val (fixed, _) = TermuxLint.autofix("termux_step_post_make_install() {\n\tinstall -Dm600 -t \"\$TERMUX_PREFIX/share/doc/tickle\" README\n}\n", f)
        val errors = TermuxLint.lint(fixed, lists).filter { it.startsWith("error") }
        assertTrue(fixed + errors, errors.isEmpty())
        assertTrue(fixed, "TERMUX_PKG_EXTRA_MAKE_ARGS=\"PREFIX=\$TERMUX_PREFIX CC=\$CC\"" in fixed && "TERMUX_PKG_BUILD_IN_SRC=true" in fixed)
        assertTrue(fixed, fixed.indexOf("TERMUX_PKG_") < fixed.indexOf("termux_step_post_make_install"))
    }

    @Test fun topLevelBuildCommandsAndUnknownFacts() {
        // what Mellum wrote for an uploaded tree: the default steps at the top level, no URLs
        val f = facts().copy(homepage = null, srcUrl = null, description = null, buildSystem = "make", depends = emptyList())
        val model = "cd \"\$TERMUX_PKG_SRCDIR\" || exit\n./configure --prefix=\"\$TERMUX_PREFIX\"\nmake\nmake install\n"
        val (fixed, done) = TermuxLint.autofix(model, f)
        assertTrue(done.toString(), done.any { "top-level" in it })
        assertFalse(fixed, Regex("""(?m)^(cd|make|\./configure)""").containsMatchIn(fixed))
        val problems = TermuxLint.lint(fixed, lists)
        assertTrue(problems.joinToString("\n"), problems.none { it.startsWith("error") })
        assertTrue(problems.joinToString("\n"), problems.any { "HOMEPAGE is TODO" in it } && problems.any { "SRCURL is TODO" in it })
        // a command with real work stays, and the linter explains where it belongs
        val custom = TermuxLint.autofix("gcc -o tick tick.c\n", f).first
        assertTrue(custom, "gcc -o tick tick.c" in custom)
        assertTrue(TermuxLint.lint(custom, lists).any { "outside any termux_step_" in it })
    }

    @Test fun checksThatNeedTheScan() {
        val f = facts().copy(buildSystem = "autotools", optional = listOf("hwloc → hwloc", "libunwind → libunwind"), depends = listOf("ncurses"))
        val recipe = "TERMUX_PKG_HOMEPAGE=https://example.org/tickle\nTERMUX_PKG_DEPENDS=\"ncurses\"\n\n" +
            "termux_step_configure() {\n\t./configure --enable-hwloc --with-libunwind --enable-unicode\n}\n"
        val w = TermuxLint.lintFacts(recipe, f)
        assertTrue(w.joinToString("\n"), w.any { "autotools project" in it })
        assertTrue(w.joinToString("\n"), w.any { "--enable-hwloc" in it } && w.any { "--with-libunwind" in it })
        assertFalse(w.joinToString("\n"), w.any { "unicode" in it })
        // with the library in DEPENDS the option is fine; another project's recipe isn't checked
        assertFalse(TermuxLint.lintFacts(recipe.replace("\"ncurses\"", "\"ncurses, hwloc\""), f).any { "hwloc" in it })
        assertEquals(emptyList<String>(), TermuxLint.lintFacts(recipe.replace("example.org/tickle", "example.org/other"), f))
    }

    @Test fun copiedOptionList() {
        val opts = listOf("--enable-static", "--enable-pcp", "--enable-unicode", "--with-curses", "--enable-affinity", "--enable-hwloc")
        val f = facts().copy(buildSystem = "autotools", options = opts, optional = listOf("libpcp"))
        val recipe = "TERMUX_PKG_HOMEPAGE=https://example.org/tickle\nTERMUX_PKG_EXTRA_CONFIGURE_ARGS=\"${opts.joinToString(" ")}\"\n"
        val w = TermuxLint.lintFacts(recipe, f)
        assertTrue(w.joinToString("\n"), w.any { "turns on 6 of the options" in it })
        assertTrue(w.joinToString("\n"), w.any { "--enable-pcp needs libpcp, which isn't packaged" in it })
        // one deliberate option is fine
        assertEquals(emptyList<String>(), TermuxLint.lintFacts(recipe.replace(opts.joinToString(" "), "--enable-unicode"), f))
    }

    @Test fun misspelledPrefix() {
        val w = TermuxLint.lint("TERMUX_PKG_HOMEPAGE=https://x.org\nexport TERUX_PKG_VERSION=\"3.5.3\"\nTERMUX_PGK_SRCURL=x\nMY_PKG_DIR=y\n", lists)
        assertTrue(w.joinToString("\n"), w.any { "TERUX_PKG_VERSION is misspelled" in it && "TERMUX_PKG_VERSION" in it })
        assertTrue(w.joinToString("\n"), w.any { "TERMUX_PGK_SRCURL is misspelled" in it })
        assertFalse(w.joinToString("\n"), w.any { "MY_PKG_DIR" in it })
    }

    @Test fun homepageIsNotADownload() {
        val text = "TERMUX_PKG_HOMEPAGE=https://github.com/htop-dev/htop/releases/download/3.5.3/htop-3.5.3.tar.xz\n"
        assertTrue(TermuxLint.lint(text, lists).any { "download link" in it })
        val root = tree("main.c" to "int main(){}\n", "Makefile" to "all:\n")
        assertEquals("https://github.com/htop-dev/htop",
            ProjectScanner.scan(root, "htop-3.5.3.tar.xz", null, "from https://github.com/htop-dev/htop/releases/download/3.5.3/htop-3.5.3.tar.xz", lists, null).homepage)
    }

    @Test fun plainMakefile() {
        val root = tree(
            "Makefile" to "PREFIX=/usr/local\nCC ?= gcc\nMANDIR=/usr/share/man/man1\nall:\n\t$(CC) -o tick tick.c\n",
            "tick.c" to "int main(){}\n", "LICENSE" to MIT,
            "README" to "I wrote this tool a long time ago because I needed something to count seconds while waiting.\n",
        )
        val f = ProjectScanner.scan(root, "tick-1.0.tar.gz", null, "", lists, null)
        assertEquals("make", f.buildSystem)
        assertEquals("PREFIX=\$TERMUX_PREFIX MANDIR=\$TERMUX_PREFIX/share/man/man1", f.makeArgs)
        assertNull("first-person README text is no description", f.description)
    }

    @Test fun autofixIgnoresFactsOfAnotherProject() {
        val htop = javaClass.getResource("/htop_build.sh")!!.readText()
        assertEquals(emptyList<String>(), TermuxLint.autofix(htop, facts()).second)
    }

    @Test fun autofixLeavesAGoodRecipeAlone() {
        val htop = javaClass.getResource("/htop_build.sh")!!.readText()
        val (fixed, done) = TermuxLint.autofix(htop, null)
        assertEquals(emptyList<String>(), done)
        assertEquals(TermuxLint.formatWhitespace(htop), fixed)
    }

    @Test fun recipeFinderPrefersTheOwnRecipeThenSimilar() {
        val dir = tmp.newFolder()
        fun recipe(name: String, text: String) = File(dir, "packages/$name/build.sh").apply { parentFile!!.mkdirs(); writeText(text) }
        recipe("tickle", "TERMUX_PKG_HOMEPAGE=x\n")
        recipe("clocky", "TERMUX_PKG_DEPENDS=\"libc++, ncurses\"\nTERMUX_PKG_EXTRA_CONFIGURE_ARGS=\"-DFOO=ON\"\n")
        recipe("other", "TERMUX_PKG_DEPENDS=\"libpng, openssl, zlib\"\nTERMUX_PKG_EXTRA_CONFIGURE_ARGS=\"-DBAR=ON\"\n")
        recipe("rusty", "termux_step_make() {\n\ttermux_setup_rust\n\tcargo build\n}\n")
        assertEquals("the current Termux recipe of tickle", RecipeFinder.find(dir, facts())!!.first)
        assertEquals("clocky", RecipeFinder.find(dir, facts().copy(name = "newclock"))!!.first)
        assertEquals("rusty", RecipeFinder.find(dir, facts().copy(name = "x", buildSystem = "cargo", depends = emptyList()))!!.first)
        assertNull(RecipeFinder.find(dir, facts().copy(name = "y", buildSystem = "zig")))
    }

    @Test fun urlFromTheRequest() {
        assertEquals("https://download.kde.org/stable/release-service/\${TERMUX_PKG_VERSION}/src/kteatime-\${TERMUX_PKG_VERSION}.tar.xz",
            ProjectScanner.urlFor("kteatime-26.12.0.tar.xz", "26.12.0", "from https://download.kde.org/stable/release-service/26.12.0/src/kteatime-26.12.0.tar.xz."))
        assertNull(ProjectScanner.urlFor("a-1.0.tar.gz", "1.0", "no url here"))
        assertNotNull(ProjectScanner.urlFor("a-1.0.tar.gz", null, "<https://x.org/a-1.0.tar.gz>"))
    }

    @Test fun repositoryAndDownloadUrlFromTheSource() {
        val root = tree(
            "README.md" to "Tickle: see https://github.com/someone/tickle and https://github.com/fmtlib/fmt, https://github.com/fmtlib/fmt\n",
            "CHANGELOG.md" to "## [1.2.3]\n\n[1.2.3]: https://github.com/someone/tickle/compare/v1.2.2...v1.2.3\n",
            "main.c" to "#include <wchar.h>\nint w(wchar_t c){ return wcwidth(c); }\n",
            "Makefile" to "all:\n",
        )
        val f = ProjectScanner.scan(root, "tickle-1.2.3.tar.gz", null, "", lists, null)
        assertEquals("https://github.com/someone/tickle", f.repo)
        assertEquals("https://github.com/someone/tickle/archive/refs/tags/v\${TERMUX_PKG_VERSION}.tar.gz", f.srcUrlGuess)
        assertTrue(f.depends.toString(), "libandroid-support" in f.depends)
        val draft = f.draftRecipe()
        assertTrue(draft, "TERMUX_PKG_HOMEPAGE=https://github.com/someone/tickle" in draft && f.srcUrlGuess!! in draft)
        // a URL the user gives wins, and isn't a guess
        val g = ProjectScanner.scan(root, "tickle-1.2.3.tar.gz", null, "from https://example.org/tickle-1.2.3.tar.gz", lists, null)
        assertEquals("https://example.org/tickle-\${TERMUX_PKG_VERSION}.tar.gz", g.srcUrl)
        assertNull(g.srcUrlGuess)
    }

    @Test fun tagStyleAndReleaseFiles() {
        val plain = tree("NEWS" to "What's new in version 3.5.3\n", "configure" to "#!/bin/sh\n", "configure.ac" to "AC_INIT\n", "Makefile.in" to "\n")
        assertEquals(false, ProjectScanner.vTags(plain, "3.5.3"))
        assertEquals("https://github.com/o/htop/releases/download/\${TERMUX_PKG_VERSION}/htop-\${TERMUX_PKG_VERSION}.tar.xz",
            ProjectScanner.guessUrl(plain, "https://github.com/o/htop", "htop", "3.5.3", "htop-3.5.3.tar.xz", "autotools").first)
        assertEquals("https://gitlab.com/o/unix-tree/-/archive/\${TERMUX_PKG_VERSION}/unix-tree-\${TERMUX_PKG_VERSION}.tar.gz",
            ProjectScanner.guessUrl(plain, "https://gitlab.com/o/unix-tree", "unix-tree", "3.5.3", "unix-tree-3.5.3.tar.gz", "make").first)
        assertEquals("https://download.kde.org/stable/release-service/\${TERMUX_PKG_VERSION}/src/kclock-\${TERMUX_PKG_VERSION}.tar.xz",
            ProjectScanner.guessUrl(plain, null, "kclock", "26.12.0", "kclock-26.12.0.tar.xz", "cmake+ecm").first)
        assertNull(ProjectScanner.guessUrl(plain, null, "x", "1.0", "x-1.0.tar.gz", "make").first)
    }

    @Test fun optionsTermuxSwitchesOff() {
        val off = ProjectScanner.termuxOff(listOf("-DFOO_BUILD_TESTS=ON  (tests)", "-DFOO_EXAMPLES=OFF  (x)", "-DFOO_GUI=ON  (gui)", "-DWITH_DOCS=ON  (d)"),
            "include(CTest)\n", "cmake")
        assertEquals(listOf("-DFOO_BUILD_TESTS=OFF", "-DWITH_DOCS=OFF", "-DBUILD_TESTING=OFF"), off)
        assertEquals(listOf("-Dtests=false", "-Ddocs=disabled"), ProjectScanner.termuxOff(listOf("-Dtests=true  (boolean)", "-Ddocs=auto  (feature)"), "", "meson"))
    }

    @Test fun autofixRestoresDroppedSteps() {
        val f = facts().copy(name = "blip", buildSystem = "cargo", depends = emptyList(), homepage = "https://github.com/someone/blip")
        val model = "TERMUX_PKG_HOMEPAGE=https://github.com/someone/blip\n\ntermux_step_make() {\n\ttermux_setup_rust\n\tcargo build --release --target \$CARGO_TARGET_NAME\n}\n"
        val (fixed, done) = TermuxLint.autofix(model, f)
        assertTrue(done.toString(), done.any { "termux_step_make_install()" in it } && done.none { "termux_step_make()" in it })
        assertEquals(1, Regex("""(?m)^termux_step_make\(\)""").findAll(fixed).count())
        assertTrue(fixed, "target/\$CARGO_TARGET_NAME/release/blip" in fixed)
    }

    @Test fun buildToolsAreNotDependencies() {
        val model = "TERMUX_PKG_HOMEPAGE=https://example.org/tickle\nTERMUX_PKG_DEPENDS=\"golang, ncurses\"\nTERMUX_PKG_BUILD_DEPENDS=\"golang\"\n\n" +
            "termux_step_make() {\n\ttermux_setup_golang\n\tgo build\n}\n"
        val (fixed, done) = TermuxLint.autofix(model, null)
        // build tools go from BUILD_DEPENDS; a runtime dependency may be real (delve runs go), so it's only questioned
        assertTrue(fixed, "TERMUX_PKG_DEPENDS=\"golang, ncurses\"" in fixed && "BUILD_DEPENDS" !in fixed)
        assertEquals(1, done.count { "removed golang" in it })
        assertTrue(TermuxLint.lintFacts(fixed, facts().copy(buildSystem = "go")).any { "golang in TERMUX_PKG_DEPENDS" in it })
    }

    @Test fun topLevelCmakeOfACmakeProject() {
        val f = facts().copy(buildSystem = "cmake")
        val model = "TERMUX_PKG_HOMEPAGE=https://example.org/tickle\ncmake \\\n\t-DCMAKE_BUILD_TYPE=Release \\\n\t.\nmake\n" +
            "termux_step_post_make_install() {\n\tcmake --install .\n}\n"
        val (fixed, _) = TermuxLint.autofix(model, f)
        assertFalse(fixed, Regex("""(?m)^(cmake|make|\s+-DCMAKE_BUILD_TYPE)""").containsMatchIn(fixed))
        assertTrue("steps keep their commands", "\tcmake --install ." in fixed)
        // without the scan, a top-level cmake stays for the linter to explain
        assertTrue(TermuxLint.autofix(model, null).first.contains("cmake \\"))
    }

    @Test fun autogenOnAReleaseTarball() {
        val f = facts().copy(buildSystem = "autotools")
        val recipe = "TERMUX_PKG_HOMEPAGE=https://example.org/tickle\n\ntermux_step_pre_configure() {\n\t./autogen.sh\n}\n"
        assertTrue(TermuxLint.lintFacts(recipe, f).any { "already has a ./configure" in it })
        assertFalse(TermuxLint.lintFacts(recipe, f.copy(buildSystem = "autotools-no-configure")).any { "already has" in it })
    }

    @Test fun draftReplacesARecipeThatStaysBroken() {
        val f = facts().copy(buildSystem = "cmake")
        val broken = "TERMUX_PKG_HOMEPAGE=https://example.org/tickle\n\ntermux_step_install() {\n\tmake install\n}\n"
        val draft = TermuxLint.betterDraft(broken, f, lists)
        assertNotNull(draft)
        assertTrue(draft!!, "TERMUX_PKG_SHA256=${f.sha256}" in draft)
        // a clean recipe, or one for another project, stays
        assertNull(TermuxLint.betterDraft(draft, f, lists))
        assertNull(TermuxLint.betterDraft(broken.replace("example.org/tickle", "example.org/other"), f, lists))
    }
}
