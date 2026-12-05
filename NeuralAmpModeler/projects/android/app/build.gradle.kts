plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.compose)
}

val repoRigsDir = rootProject.file("../../../rigs")
val stagedRigsDir = layout.buildDirectory.dir("generated/volumRigsAssets")

val syncVoLumRigsAssets by tasks.registering(Sync::class) {
    from(repoRigsDir) {
        exclude("**/.gitkeep")
    }
    into(stagedRigsDir.map { it.dir("VoLumRigs") })
}

android {
    namespace = "com.volum.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.volum.android"
        minSdk = 29
        targetSdk = 35
        versionCode = 1
        versionName = "1.4.0-android"
        resValue("string", "app_name", "VoLum")
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }

    buildTypes {
        debug {
            isMinifyEnabled = false
        }
    }

    sourceSets {
        getByName("main") {
            assets.srcDir(stagedRigsDir)
        }
        getByName("androidTest") {
            java.srcDir("../harness/src/sharedTest/kotlin")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures {
        compose = true
    }
    packaging {
        resources.excludes += setOf("META-INF/AL2.0", "META-INF/LGPL2.1", "META-INF/LICENSE*")
    }
}

tasks.named("preBuild") {
    dependsOn(syncVoLumRigsAssets)
}

kotlin {
    jvmToolchain(17)
}

dependencies {
    implementation(project(":core"))
    implementation(project(":harness"))
    implementation(project(":design"))
    implementation(project(":ui-a"))
    implementation(project(":engine"))

    implementation(libs.activity.compose)
    implementation(libs.core.ktx)

    testImplementation(libs.junit)

    androidTestImplementation(platform(libs.compose.bom))
    androidTestImplementation(libs.compose.ui.test.junit4)
    androidTestImplementation(libs.androidx.test.runner)
    androidTestImplementation(libs.androidx.test.ext.junit)
    androidTestImplementation(libs.junit)
}
