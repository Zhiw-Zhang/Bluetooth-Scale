plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "org.analogcircuit.scale"
    compileSdk = 35

    defaultConfig {
        applicationId = "org.analogcircuit.scale"
        minSdk = 26
        targetSdk = 35
        versionCode = 2
        versionName = "0.1.1"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    val fixtureDirectory = providers.gradleProperty("scaleProtocolFixtures").orElse("../../tests/protocol")
    sourceSets.getByName("test").resources.srcDir(fixtureDirectory.get())
}

kotlin {
    jvmToolchain(17)
}

dependencies {
    testImplementation("junit:junit:4.13.2")
}
