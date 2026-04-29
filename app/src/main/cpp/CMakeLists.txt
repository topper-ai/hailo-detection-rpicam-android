cmake_minimum_required(VERSION 3.10.2)

project("HailoDetectionRpicam")

add_library(
        hailo-native-lib
        SHARED
        hailo-native-lib.cpp
        utils.cpp)

find_library(
        log-lib
        log)


# Ensure HailoRT headers are included
include_directories(${CMAKE_SOURCE_DIR}/include)
include_directories(${CMAKE_SOURCE_DIR}/include/hailo)
include_directories(${CMAKE_SOURCE_DIR}/include/opencv4)

# Import prebuilt libraries from jniLibs
add_library(hailort SHARED IMPORTED)
set_target_properties(hailort PROPERTIES
    IMPORTED_LOCATION ${CMAKE_SOURCE_DIR}/../jniLibs/${ANDROID_ABI}/libhailort.so
)

add_library(opencv_java4 SHARED IMPORTED)
set_target_properties(opencv_java4 PROPERTIES
    IMPORTED_LOCATION ${CMAKE_SOURCE_DIR}/../jniLibs/${ANDROID_ABI}/libopencv_java4.so
)


# Link only against log-lib
target_link_libraries(
        hailo-native-lib
        ${log-lib}
        hailort
        opencv_java4
)
