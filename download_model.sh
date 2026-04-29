#!/bin/bash
# Downloads the YOLOv8s HEF model for the Hailo Detection app

MODEL_URL="https://hailo-model-zoo.s3.eu-west-2.amazonaws.com/ModelZoo/Compiled/v2.17.0/hailo8/yolov8s.hef"
MODEL_DIR="app/src/main/assets/models"
MODEL_FILE="$MODEL_DIR/yolov8s.hef"

if [ -f "$MODEL_FILE" ]; then
    echo "Model already exists at $MODEL_FILE"
    exit 0
fi

mkdir -p "$MODEL_DIR"

echo "Downloading yolov8s.hef..."
if command -v wget &> /dev/null; then
    wget -O "$MODEL_FILE" "$MODEL_URL"
elif command -v curl &> /dev/null; then
    curl -L -o "$MODEL_FILE" "$MODEL_URL"
else
    echo "Error: wget or curl is required to download the model."
    exit 1
fi

echo "Model downloaded to $MODEL_FILE"
