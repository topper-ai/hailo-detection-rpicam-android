import java.net.URL

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.jetbrains.kotlin.android)
}

val modelUrl = "https://hailo-model-zoo.s3.eu-west-2.amazonaws.com/ModelZoo/Compiled/v2.17.0/hailo8/yolov8s.hef"
val modelFile = file("src/main/assets/models/yolov8s.hef")

tasks.register("downloadModel") {
    description = "Downloads the YOLOv8s HEF model if not already present"
    outputs.file(modelFile)
    doLast {
        if (!modelFile.exists()) {
            println("Downloading yolov8s.hef model...")
            modelFile.parentFile.mkdirs()
            URL(modelUrl).openStream().use { input ->
                modelFile.outputStream().use { output ->
                    input.copyTo(output)
                }
            }
            println("Model downloaded to ${modelFile.absolutePath}")
        } else {
            println("Model already exists at ${modelFile.absolutePath}")
        }
    }
}

tasks.configureEach {
    if (name.startsWith("merge") && name.endsWith("Assets")) {
        dependsOn("downloadModel")
    }
}

android {
    namespace = "com.hailo.hailodetectionrpicam"
    compileSdk = 34

    defaultConfig {
        applicationId = "com.hailo.hailodetectionrpicam"
        minSdk = 26
        targetSdk = 34
        versionCode = 1
        versionName = "1.0"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        ndk {
            abiFilters += "arm64-v8a"
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_1_8
        targetCompatibility = JavaVersion.VERSION_1_8
    }
    kotlinOptions {
        jvmTarget = "1.8"
    }
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
        }
    }
    packaging {
        jniLibs.pickFirsts.add("lib/arm64-v8a/libc++_shared.so")
        // Don't compress HEF model files for faster access
        resources.excludes.add("**/*.hef")
    }

    // Configure assets - don't compress .hef files
    androidResources {
        noCompress += "hef"
    }

    sourceSets {
        getByName("main") {
            assets.srcDirs("src/main/assets")
        }
    }
}

dependencies {

    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.appcompat)
    implementation(libs.material)
    implementation(libs.androidx.camera.core)
    implementation(libs.androidx.camera.camera2)
    implementation(libs.androidx.camera.lifecycle)
    implementation(libs.androidx.camera.view)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.junit)
    androidTestImplementation(libs.androidx.espresso.core)
}