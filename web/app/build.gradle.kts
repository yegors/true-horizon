// The app's flight display for the browser: the app's own Kotlin (app/android), compiled to
// JavaScript, against small stand-ins for the parts of Android and Filament's Java API it uses
// (src/). What the stand-ins do is in src/README.md. web/build.py runs this and serves the result.
plugins {
    kotlin("multiplatform") version "2.5.0"
}

// The app's files compiled here, unchanged. Everything else of the app's is Android's alone.
val appFiles = listOf(
    "FlightDisplay.kt", "FlightGeometry.kt", "Instruments.kt", "MapInset.kt",
    "gpu/Batch.kt", "gpu/Glyphs.kt", "gpu/Pace.kt", "gpu/Stage.kt",
    "world/AirWalls.kt", "world/Airfield.kt", "world/Geo.kt", "world/PathHold.kt", "world/Sky.kt", "world/Terrain.kt",
    "link/Wire.kt", "link/Pairing.kt",
    // Airspace as MapInset.kt draws it: the panel's rules about it, with nothing of Android in them.
    "ui/MapAirspace.kt",
)

kotlin {
    js(IR) {
        browser()
        binaries.executable()
        useEsModules()
        compilerOptions { freeCompilerArgs.add("-Xsuppress-warning=NOTHING_TO_INLINE") }
    }
    sourceSets {
        val jsMain by getting {
            kotlin.srcDir("src")
            kotlin.srcDir("../../app/android/app/src/main/kotlin")
            kotlin.include("android/**", "androidx/**", "java/**", "javax/**", "com/**", "org/truehorizon/web/**")
            kotlin.include(appFiles.map { "org/truehorizon/app/$it" })
        }
    }
}
