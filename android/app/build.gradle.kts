plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}
android {
    namespace = "com.nnsdr.remote"
    compileSdk = 34
    defaultConfig {
        applicationId = "com.nnsdr.remote"
        minSdk = 26
        targetSdk = 34
        versionCode = 7
        versionName = "0.5.0"
    }
    // Release signing comes from ~/.gradle/gradle.properties (NNSDR_*), never from the repo.
    val keystorePath = providers.gradleProperty("NNSDR_STORE_FILE").orNull
    if (keystorePath != null) {
        signingConfigs.create("release") {
            storeFile = file(keystorePath)
            storePassword = providers.gradleProperty("NNSDR_STORE_PASSWORD").get()
            keyAlias = providers.gradleProperty("NNSDR_KEY_ALIAS").get()
            keyPassword = providers.gradleProperty("NNSDR_KEY_PASSWORD").get()
        }
    }
    buildTypes {
        release {
            isMinifyEnabled = false
            if (keystorePath != null) signingConfig = signingConfigs.getByName("release")
        }
    }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    sourceSets["main"].java.srcDir("src/main/kotlin")
    sourceSets["test"].java.srcDir("src/test/kotlin")
}
dependencies {
    implementation("com.squareup.okhttp3:okhttp:4.12.0")
    testImplementation("junit:junit:4.13.2")
}
