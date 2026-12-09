pluginManagement {
    repositories {
        google()
        // Google's GCS mirror of Maven Central avoids HTTP 429 rate-limits on shared CI runners;
        // mavenCentral() and gradlePluginPortal() remain as fallbacks for unmirrored artifacts.
        maven { url = uri("https://maven-central.storage-download.googleapis.com/maven2") }
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        maven { url = uri("https://maven-central.storage-download.googleapis.com/maven2") }
        mavenCentral()
    }
}

rootProject.name = "VoLumAndroid"

include(":core", ":harness", ":design", ":ui-a", ":engine", ":app")
