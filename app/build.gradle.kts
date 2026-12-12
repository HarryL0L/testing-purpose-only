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
        versionCode = 1
        versionName = "0.1.0"

        ndk {
            abiFilters += listOf("arm64-v8a", "armeabi-v7a")
        }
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

    // One APK per ABI, plus a universal one.
    splits {
        abi {
            isEnable = true
            reset()
            include("arm64-v8a", "armeabi-v7a")
            isUniversalApk = true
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

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
