import java.io.File

plugins {
    id("com.android.application")
}

android {
    namespace = "dev.lwjgllauncher"
    compileSdk = 36
    // Same NDK the GL4ALL app library was built and tested with (r28c).
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "dev.lwjgllauncher"
        minSdk = 26          // Android 8.0
        targetSdk = 36
        versionCode = 6
        versionName = "0.2.4"

        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_static")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            // Sideloaded builds: sign with the debug key until a release key is set up.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    // One APK per ABI, plus a universal one. Flavors rather than ABI splits:
    // each APK bundles only its own ABI's Java runtime (assets can't be split).
    flavorDimensions += "abi"
    productFlavors {
        create("arm64") {
            dimension = "abi"
            ndk { abiFilters += "arm64-v8a" }
        }
        create("armv7") {
            dimension = "abi"
            ndk { abiFilters += "armeabi-v7a" }
        }
        create("universal") {
            dimension = "abi"
            ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        }
    }

    packaging {
        jniLibs {
            // Extract native libraries to nativeLibraryDir as real files. The JVM
            // runtime and GL4ALL are loaded by path from there, and the launcher
            // checks which ones are present.
            useLegacyPackaging = true
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.6"
        }
    }

    androidResources {
        // The runtime tarballs are xz already: store them, don't deflate them again.
        noCompress += "xz"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

dependencies {
    // xz decoder for the bundled Java runtime (public domain, no native code)
    implementation("org.tukaani:xz:1.10")
}

// --- Extra assets: the Java runtime self-test jar, and the Java runtime itself ---

// src/javatest: compiled for Java 8, so the same jar tests every runtime.
val compileJavaTest = tasks.register<JavaCompile>("compileJavaTest") {
    source = fileTree("src/javatest/java")
    classpath = files()
    destinationDirectory.set(layout.buildDirectory.dir("javatest/classes"))
    options.release.set(8)
    options.compilerArgs.add("-Xlint:-options")
}
val javaTestJar = tasks.register<Jar>("javaTestJar") {
    from(compileJavaTest)
    archiveFileName.set("javatest.jar")
    destinationDirectory.set(layout.buildDirectory.dir("javatest"))
}

// Runtime tarballs from scripts/jdk/build-jdk.sh: build-jdk/ at the top of the
// repository, or -PjdkRuntimeDir=<dir>. Without one the APK has no runtime.
val jdkRuntimeDir: String = providers.gradleProperty("jdkRuntimeDir")
    .getOrElse(rootProject.file("build-jdk").path)

abstract class ExtraAssetsTask : DefaultTask() {
    @get:InputFiles
    abstract val testJar: ConfigurableFileCollection

    /** jdk21-android-<arch>.tar.xz files, if any */
    @get:InputFiles
    abstract val runtimes: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @TaskAction
    fun run() {
        val out = outputDir.get().asFile
        out.deleteRecursively()
        testJar.singleFile.copyTo(File(out, "javatest.jar"))
        val abi = mapOf("arm64" to "arm64-v8a", "arm" to "armeabi-v7a")
        for (f in runtimes.files) {
            val m = Regex("""(jdk\d+)-android-(arm64|arm)\.tar\.xz""").matchEntire(f.name) ?: continue
            val name = "runtimes/${m.groupValues[1]}-${abi[m.groupValues[2]]}.tar.xz"
            f.copyTo(File(out, name))
            logger.lifecycle("bundling Java runtime ${f.path} as assets/$name")
        }
    }
}

androidComponents {
    onVariants { variant ->
        // the runtime archs this flavor's APK runs: arm64, arm (armv7), or both
        val archs = when (variant.flavorName) {
            "arm64" -> listOf("arm64")
            "armv7" -> listOf("arm")
            else -> listOf("arm64", "arm")
        }
        val task = tasks.register<ExtraAssetsTask>("${variant.name}ExtraAssets") {
            testJar.from(javaTestJar)
            runtimes.from(fileTree(jdkRuntimeDir) { archs.forEach { include("jdk*-android-$it.tar.xz") } })
        }
        variant.sources.assets?.addGeneratedSourceDirectory(task, ExtraAssetsTask::outputDir)
    }
}
