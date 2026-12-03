plugins {
    id("com.android.application")
}

android {
    namespace = "com.termux.waycomp"
    compileSdk = 34

    defaultConfig {
        applicationId = "com.termux.waycomp"
        minSdk = 29 // Android 10 (API 29) required for ASurfaceControl / ASurfaceTransaction
        targetSdk = 34
        versionCode = 1
        versionName = "0.1.0"

        ndk {
            abiFilters += listOf("arm64-v8a")
        }

        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++20 -Wall -Wextra"
                arguments += listOf("-DANDROID_STL=c++_shared")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
