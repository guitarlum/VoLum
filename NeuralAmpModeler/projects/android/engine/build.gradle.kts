plugins {
    alias(libs.plugins.android.library)
    alias(libs.plugins.kotlin.android)
}

fun detectNdkVersion(): String? {
    providers.gradleProperty("volum.ndkVersion").orNull?.takeIf { it.isNotBlank() }?.let { return it }
    System.getenv("ANDROID_NDK_VERSION")?.takeIf { it.isNotBlank() }?.let { return it }
    val pin = file("${System.getProperty("user.home")}/volum-android/ndk-version.txt")
    if (pin.isFile) {
        pin.readText().trim().takeIf { it.isNotEmpty() }?.let { return it }
    }
    val sdkRoot = System.getenv("ANDROID_HOME") ?: System.getenv("ANDROID_SDK_ROOT") ?: return null
    val ndkDir = file("$sdkRoot/ndk")
    if (ndkDir.isDirectory) {
        return ndkDir.listFiles()?.filter { it.isDirectory }?.map { it.name }?.sorted()?.lastOrNull()
    }
    return null
}

android {
    namespace = "com.volum.engine"
    compileSdk = 35
    detectNdkVersion()?.let { ndkVersion = it }

    defaultConfig {
        minSdk = 29
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                cppFlags += listOf("-O3", "-DNDEBUG")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("CMakeLists.txt")
        }
    }

    sourceSets {
        getByName("androidTest").assets.srcDirs(
            "$rootDir/../../tests/golden_rigs",
            "$rootDir/../../../rigs/Ampete One",
            "$rootDir/../../../rigs/PrePedals",
        )
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

kotlin {
    jvmToolchain(17)
}

dependencies {
    androidTestImplementation(libs.androidx.test.runner)
    androidTestImplementation(libs.androidx.test.ext.junit)
}
