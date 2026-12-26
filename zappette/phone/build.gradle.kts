import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}
// Adresses proposées à la première ouverture, facultatives : zappette.tele et zappette.regie dans local.properties.
val local = Properties().apply { rootProject.file("local.properties").takeIf { it.exists() }?.reader()?.use { load(it) } }
fun texte(cle: String) = "\"" + local.getProperty(cle, "").replace("\\", "\\\\").replace("\"", "\\\"") + "\""

android {
    namespace = "fr.yormede.zappette"
    compileSdk = 37
    buildToolsVersion = "36.0.0"
    defaultConfig {
        applicationId = "fr.yormede.zappette"
        minSdk = 26
        // 36 et pas 37 : à partir de 37, l'accès au réseau local demande une autorisation de plus.
        targetSdk = 36
        versionCode = 3
        versionName = "1.2"
        buildConfigField("String", "TELE", texte("zappette.tele"))
        buildConfigField("String", "REGIE", texte("zappette.regie"))
    }
    buildFeatures { compose = true; buildConfig = true }
    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    testOptions {
        unitTests.isIncludeAndroidResources = true
        unitTests.all {
            it.maxParallelForks = 4
            it.maxHeapSize = "2g"
            it.testLogging { events("passed", "failed", "skipped") }
        }
    }
}
dependencies {
    val bom = platform("androidx.compose:compose-bom:2026.09.00") // les suivants exigent android-37.1
    implementation(bom)
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-core")
    implementation("androidx.activity:activity-compose:1.13.1")
    implementation("androidx.core:core-ktx:1.20.0")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.11.0")
    testImplementation(bom)
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.18")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    debugImplementation(bom)
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
