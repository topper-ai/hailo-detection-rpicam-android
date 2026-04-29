# Hailo Models

HEF model files in this directory are packaged into the APK and copied to the app's cache at runtime.

## Default model

`yolov8s.hef` is downloaded automatically during the Gradle build from the [Hailo Model Zoo](https://hailo-model-zoo.s3.eu-west-2.amazonaws.com/ModelZoo/Compiled/v2.17.0/hailo8/yolov8s.hef). You can also run `./download_model.sh` from the project root.

## Custom models

1. Place your `.hef` file in this directory
2. Update `MODEL_NAME` in `MainActivity.kt` to match your filename
3. Rebuild the app

