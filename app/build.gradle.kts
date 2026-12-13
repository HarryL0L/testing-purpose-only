import java.net.URI
import java.security.MessageDigest

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.compose)
}

// Pass -PllamaAbis=arm64-v8a,x86_64 to also build for the emulator.
val llamaAbis = (findProperty("llamaAbis") as String? ?: "arm64-v8a").split(",").map { it.trim() }

android {
    namespace = "io.github.harryl0l.llamachat"
    compileSdk {
        version = release(37)
    }
    ndkVersion = "29.0.14206865"

    defaultConfig {
        applicationId = "io.github.harryl0l.llamachat"
        minSdk = 31 // Android 12: Material You dynamic color
        targetSdk = 36
        versionCode = 1
        versionName = "1.0.0-b12111"

        ndk { abiFilters += llamaAbis }

        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DCMAKE_BUILD_TYPE=Release",
                    "-DBUILD_SHARED_LIBS=ON",
                    "-DLLAMA_BUILD_APP=OFF",
                    "-DLLAMA_BUILD_COMMON=ON",
                    "-DLLAMA_BUILD_TOOLS=OFF",
                    "-DLLAMA_BUILD_MTMD=ON",   // multimodal (vision) library only
                    "-DLLAMA_BUILD_EXAMPLES=OFF",
                    "-DLLAMA_BUILD_TESTS=OFF",
                    "-DLLAMA_BUILD_SERVER=OFF",
                    "-DLLAMA_OPENSSL=OFF",
                    "-DMTMD_VIDEO=OFF",       // video frames are decoded by Android, not ffmpeg
                    "-DGGML_NATIVE=OFF",
                    "-DGGML_BACKEND_DL=ON",
                    "-DGGML_CPU_ALL_VARIANTS=ON",
                    "-DGGML_LLAMAFILE=OFF",
                )
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.6"
        }
    }

    // "standard": CPU only. "experimental": + llama.cpp Vulkan backend and libadrenotools, so Adreno
    // GPUs can run with a custom Vulkan driver (e.g. Mesa Turnip). arm64 only, installs side by side.
    flavorDimensions += "gpu"
    productFlavors {
        create("standard") {
            dimension = "gpu"
            isDefault = true
            buildConfigField("boolean", "GPU_EXPERIMENTAL", "false")
        }
        create("experimental") {
            dimension = "gpu"
            applicationIdSuffix = ".experimental"
            versionNameSuffix = "-vulkan-experimental"
            buildConfigField("boolean", "GPU_EXPERIMENTAL", "true")
            externalNativeBuild { cmake { arguments += listOf("-DLLAMACHAT_VULKAN=ON", "-DLLAMACHAT_MALI=ON") } }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            // Signed with the debug key so the release APK installs out of the box.
            // Replace with your own signingConfig before distributing.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    packaging {
        // ggml loads its CPU backend variants from the native lib dir at runtime,
        // so the .so files must be extracted to disk.
        jniLibs.useLegacyPackaging = true
        resources.excludes += "/META-INF/{AL2.0,LGPL2.1}"
    }
}

// ShellCheck for the on-device code checks (engine/CodeTools.kt): the official static arm64 Linux
// build, pinned and checksum-verified, packaged as lib/arm64-v8a/libshellcheck.so. Android only runs
// programs from the app's native library folder, hence the .so name (it's an executable, extracted
// at install thanks to useLegacyPackaging). Extracting the .tar.xz needs `tar` with xz support.
abstract class FetchShellcheck : DefaultTask() {
    @get:Input abstract val version: Property<String>
    @get:Input abstract val sha256: Property<String>
    @get:OutputDirectory abstract val outputDir: DirectoryProperty

    @TaskAction
    fun fetch() {
        val v = version.get()
        val work = temporaryDir.apply { deleteRecursively(); mkdirs() }
        val archive = File(work, "shellcheck.tar.xz")
        URI("https://github.com/koalaman/shellcheck/releases/download/v$v/shellcheck-v$v.linux.aarch64.tar.xz")
            .toURL().openStream().use { input -> archive.outputStream().use { input.copyTo(it) } }
        val digest = MessageDigest.getInstance("SHA-256").digest(archive.readBytes())
            .joinToString("") { "%02x".format(it) }
        check(digest == sha256.get()) { "shellcheck download: SHA-256 $digest, expected ${sha256.get()}" }
        val tar = ProcessBuilder("tar", "-xJf", archive.absolutePath, "-C", work.absolutePath).inheritIO().start()
        check(tar.waitFor() == 0) { "shellcheck: extracting the .tar.xz failed (needs tar with xz support)" }
        val out = outputDir.get().asFile.resolve("arm64-v8a").apply { deleteRecursively(); mkdirs() }
        File(work, "shellcheck-v$v/shellcheck").copyTo(File(out, "libshellcheck.so"), overwrite = true).setExecutable(true)
    }
}

val fetchShellcheck = tasks.register<FetchShellcheck>("fetchShellcheck") {
    version.set("0.12.0")
    sha256.set("ce1d8583a588c1065afc6808ee2d80746d463228323281e625300b3c5df35491")
}

androidComponents {
    onVariants { variant ->
        variant.sources.jniLibs?.addGeneratedSourceDirectory(fetchShellcheck, FetchShellcheck::outputDir)
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
        optIn.addAll(
            "androidx.compose.material3.ExperimentalMaterial3Api",
            "androidx.compose.material3.ExperimentalMaterial3ExpressiveApi",
        )
    }
}

dependencies {
    implementation(project(":imagegen"))
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.androidx.datastore.preferences)
    implementation(libs.kotlinx.coroutines.android)
    // reading uploaded source archives (.tar.gz/.tar.xz/.tar.bz2/.zip) for the code tools
    implementation("org.apache.commons:commons-compress:1.27.1")
    implementation("org.tukaani:xz:1.9")
    // the model's web tools (only when the user turns web access on): web pages to plain text
    implementation("org.jsoup:jsoup:1.18.3")

    implementation(platform(libs.compose.bom))
    implementation(libs.compose.ui)
    implementation(libs.compose.ui.tooling.preview)
    implementation(libs.compose.material3)
    implementation(libs.compose.material.icons.extended)
    debugImplementation(libs.compose.ui.tooling)
    testImplementation(libs.junit)
    testImplementation("org.json:json:20240303") // Android's org.json is only a stub in JVM tests
}
