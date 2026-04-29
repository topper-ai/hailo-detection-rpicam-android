# Hailo Detection RPi Cam

Android camera application with real-time object detection using Hailo AI accelerator on Raspberry Pi 5.

<img src="images/demo.gif" width="70%" />

## Features

- 🎥 Real-time object detection using Hailo-8 AI accelerator
- 📷 Optimized for Raspberry Pi Camera Module 3
- 🚀 YUV_420_888 to RGB conversion with proper stride handling
- 🎨 OpenCV integration for image preprocessing
- 📱 CameraX API for modern camera access
- 🔧 Native C++ JNI for high-performance inference

## Architecture

```
┌─────────────────┐
│  CameraX API    │ (Kotlin)
│  YUV_420_888    │
└────────┬────────┘
         │
         ▼
┌─────────────────┐
│   JNI Bridge    │
└────────┬────────┘
         │
         ▼
┌─────────────────┐
│  Image Preproc  │ (C++ / OpenCV)
│  YUV→RGB        │
│  Resize 640x640 │
└────────┬────────┘
         │
         ▼
┌─────────────────┐
│ Hailo Inference │ (HailoRT)
│   VStreams API  │
└────────┬────────┘
         │
         ▼
┌─────────────────┐
│ Post-processing │ (C++)
│ Bounding Boxes  │
└────────┬────────┘
         │
         ▼
┌─────────────────┐
│  Display Result │ (Kotlin)
└─────────────────┘
```

## Requirements

### Hardware
- Raspberry Pi 5 running Android (e.g, AOSP or LineageOS from [KonstaKANG](https://konstakang.com/devices/rpi5/))
- Hailo-8 AI Accelerator (M.2)
- Raspberry Pi Camera Module 3

### Software (tested version)
- Android 8.0 (API level 26) or higher
- Android Studio Koala | 2024.1.1 or later
- Android NDK 26.1.10909125 or compatible
- CMake 3.22.1 or later


## Prerequisites

### Raspberry Pi 5 Setup

Follow [this guide](docs/hailo_raspberrypi5_android_setup.md) to set up Android with Hailo-8 support on your Raspberry Pi 5.

### Required Native Libraries

Place the following `.so` files in `app/src/main/jniLibs/arm64-v8a/`:

1. **libhailort.so**: Cross-compile from HailoRT SDK for Android ARM64. Iinclude files for HailoRT 4.23.0 are already in the project under `app/src/main/cpp/include/hailo/`
2. **libopencv_java4.so**: Download from [OpenCV Android SDK](https://opencv.org/releases/) (extract from `sdk/native/libs/arm64-v8a/`). Include files for OpenCV 4.12.0 are already in the project under `app/src/main/cpp/include/opencv4/`
3. **libc++_shared.so**: Copy from Android NDK or let Gradle handle it automatically


```bash
# 1. Download OpenCV Android SDK
wget https://github.com/opencv/opencv/releases/download/4.12.0/opencv-4.12.0-android-sdk.zip
unzip opencv-4.12.0-android-sdk.zip
cp OpenCV-android-sdk/sdk/native/libs/arm64-v8a/libopencv_java4.so app/src/main/jniLibs/arm64-v8a/

# 2. Cross-compile HailoRT (requires HailoRT SDK and Android NDK)
# Follow HailoRT documentation for Android cross-compilation
# Then copy the resulting libhailort.so to app/src/main/jniLibs/arm64-v8a/

# 3. libc++_shared.so (optional - Gradle usually handles this)
cp $ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so \
   app/src/main/jniLibs/arm64-v8a/
```

## Setup Instructions

### 1. Clone the Repository

```bash
git clone https://github.com/YOUR_USERNAME/hailo-detection-rpicam.git
cd hailo-detection-rpicam`
```

### 2. Download the Model

The YOLOv8s HEF model is **downloaded automatically** during the Gradle build. No manual step is needed.

Alternatively, you can download it manually:

```bash
./download_model.sh
```

This fetches the model from the [Hailo Model Zoo](https://hailo-model-zoo.s3.eu-west-2.amazonaws.com/ModelZoo/Compiled/v2.17.0/hailo8/yolov8s.hef) into `app/src/main/assets/models/`.

### 3. Configure Hailo Device Permissions

The app requires access to `/dev/hailo0`. Make sure your device has proper permissions:

```bash
# On your Android device (via adb shell)
sudo chmod 666 /dev/hailo0
```

For persistent permissions, add a udev rule on your system.

### 4. Build and Run

1. Open the project in Android Studio
2. Connect your Raspberry Pi 5 running Android
3. Click **Run** (or Ctrl+R / Cmd+R)

> The model will be downloaded automatically on the first build if not already present.

## Project Structure

```
HailoDetectionRpicam/
├── app/
│   ├── src/
│   │   ├── main/
│   │   │   ├── assets/
│   │   │   │   └── models/          # HEF models (auto-downloaded)
│   │   │   │       └── yolov8s.hef  # Downloaded at build time
│   │   │   ├── cpp/                 # Native C++ code
│   │   │   │   ├── hailo-native-lib.cpp
│   │   │   │   ├── utils.hpp
│   │   │   │   ├── CMakeLists.txt
│   │   │   │   └── include/
│   │   │   │       └── hailo/       # HailoRT headers
│   │   │   ├── java/
│   │   │   │   └── com/hailo/hailodetectionrpicam/
│   │   │   │       └── MainActivity.kt
│   │   │   ├── jniLibs/
│   │   │   │   └── arm64-v8a/       # All native libraries
│   │   │   │       ├── libhailort.so
│   │   │   │       ├── libopencv_java4.so
│   │   │   │       └── libc++_shared.so
│   │   │   └── res/                 # Android resources
│   │   └── AndroidManifest.xml
│   └── build.gradle.kts
├── gradle/
├── README.md
└── .gitignore
```

## How It Works

### Inference Pipeline

1. **Camera Capture**: CameraX ImageAnalysis captures frames in YUV_420_888 format at 720p
2. **Data Transfer**: YUV planes (Y, U, V) are passed to C++ via JNI
3. **Preprocessing**:
   - Handle row strides and pixel strides (padding/interleaving)
   - Convert YUV → RGB using OpenCV
   - Flip 180° to correct Raspberry Pi Camera v3 orientation
   - Resize to 640×640 for model input
4. **Inference**: Run inference on Hailo accelerator using VStreams API
5. **Post-processing**: Parse detections and draw bounding boxes
6. **Display**: Return annotated RGB frame to Kotlin for display


## Configuration

### Change Target Resolution

Edit `MainActivity.kt`:

```kotlin
val imageAnalysis = ImageAnalysis.Builder()
    .setTargetResolution(Size(1280, 720))  // Change resolution here
    .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
    .build()
```

### Adjust Detection Threshold

Edit `hailo-native-lib.cpp`:

```cpp
// Visualization parameters: confidence threshold, max boxes, etc.
VisualizationParams vis_params{0.3, 50, std::nullopt, std::nullopt};
//                             ^^^
//                         Confidence threshold (0.3 = 30%)
```

### Use Different Model

1. Copy your `.hef` file to `app/src/main/assets/models/`
2. Update `MODEL_NAME` in `MainActivity.kt`
3. Update the postprocessing logic in `hailo-native-lib.cpp`
4Rebuild the app

## Troubleshooting

### "Failed to open device file /dev/hailo0"

**Solution**: Grant permissions to the Hailo device:
```bash
sudo chmod 666 /dev/hailo0
```

### "Failed to load HEF"

**Possible causes**:
- Model file not in `app/src/main/assets/models/`
- Model name mismatch in `MODEL_NAME` constant
- Corrupted HEF file

**Solution**: Check logcat for the exact path being used and verify the file exists.

### Camera upside down

**Solution**: The app already includes a 180° flip for RPi Camera v3. If your camera orientation differs, adjust the flip in `hailo-native-lib.cpp`:

```cpp
cv::flip(rgbOriginal, rgbFlipped, -1);  // -1 = 180°, 0 = vertical, 1 = horizontal
```

## Development

### Debug Logging

All logs use the `hailo-native-lib` tag. Filter in logcat:

```bash
adb logcat -s hailo-native-lib CameraPreview
```

### Rebuild Native Library

```bash
# From Android Studio
Build → Refresh Linked C++ Projects
Build → Clean Project
Build → Rebuild Project
```
