/**
 * @file hailo-native-lib.cpp
 * @brief Native C++ library for Hailo AI inference on Android
 *
 * This library provides JNI bindings for real-time object detection using the Hailo-8 AI accelerator.
 * It handles:
 * - YUV_420_888 image format conversion from Android Camera2/CameraX
 * - RGB conversion and preprocessing for neural network input
 * - Hailo AI accelerator inference using VStreams API
 * - Post-processing and bounding box visualization
 *
 * The inference pipeline:
 * 1. Receive YUV_420_888 planes from Android camera (Y, U, V separate planes)
 * 2. Convert YUV → RGB using OpenCV
 * 3. Flip image 180° to correct orientation for Raspberry Pi Camera v3
 * 4. Resize to 640×640 for YOLOv8 model input
 * 5. Run inference on Hailo AI accelerator using the synchronous
 * 6. Post-process detections and draw bounding boxes
 * 7. Return annotated RGB frame to Java/Kotlin layer
 *
 * @author topper-ai
 * @date April 2026
 */

#include <jni.h>
#include <android/log.h>
#include <sys/mman.h>

#include "hailo/hailort.hpp"
#include "utils.hpp"

#include <opencv2/opencv.hpp>
#include <vector>
#include <string>

// Android logging configuration
#define LOG_TAG "hailo-native-lib"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

using namespace hailort;


/**
 * @class HailoInference
 * @brief Manages Hailo AI accelerator initialization and inference operations
 *
 * This class encapsulates all Hailo-related operations including:
 * - Device initialization and HEF model loading
 * - VStream creation for input/output data transfer
 * - Image preprocessing (YUV→RGB conversion, resizing)
 * - Inference execution (synchronous)
 * - Post-processing and visualization
 */
class HailoInference {
public:
    HailoInference() = default;
    ~HailoInference() = default;

    // Hailo runtime objects for managing the AI accelerator
    std::shared_ptr<hailort::VDevice> m_vdevice;                          // Virtual device handle
    std::shared_ptr<hailort::ConfiguredNetworkGroup> m_network_group;     // Configured neural network
    std::vector<hailort::InputVStream> m_input_vstreams;                  // Input data streams
    std::vector<hailort::OutputVStream> m_output_vstreams;                // Output data streams
    std::vector<std::vector<uint8_t>> m_input_buffers;                    // Pre-allocated input buffers
    std::vector<std::vector<uint8_t>> m_output_buffers;                   // Pre-allocated output buffers
    std::string m_hef_path;                                               // Path to HEF model file (set during init)

    // Visualization parameters for bounding boxes (confidence threshold, line thickness, etc.)
    VisualizationParams vis_params{0.3, 50, std::nullopt, std::nullopt};

    /**
     * @brief Initialize Hailo AI accelerator and load neural network model
     *
     * This method performs the complete initialization sequence:
     * 1. Create VDevice to access the Hailo-8 accelerator
     * 2. Load the HEF file containing the compiled neural network
     * 3. Configure network groups with default parameters
     * 4. Create input/output VStreams for efficient data transfer
     * 5. Allocate buffers for input/output data
     *
     * @param env JNI environment pointer
     * @param thiz Java/Kotlin object reference
     * @param hef_path Path to the HEF model file
     */
    void init(JNIEnv* env, jobject thiz, jstring hef_path) {
        using namespace hailort;

        // Convert jstring to C++ string
        const char *path_cstr = env->GetStringUTFChars(hef_path, nullptr);
        m_hef_path = std::string(path_cstr);
        env->ReleaseStringUTFChars(hef_path, path_cstr);

        LOGI("Initializing Hailo with HEF: %s", m_hef_path.c_str());

        try {
            // Create VDevice
            auto vdevice_exp = VDevice::create();
            if (!vdevice_exp) {
                LOGI("Failed to create vdevice");
                return;
            }
            m_vdevice = std::move(vdevice_exp.value());
            LOGI("VDevice created");

            // Load HEF from the provided path
            auto hef_exp = Hef::create(m_hef_path);
            if (!hef_exp) {
                LOGI("Failed to load HEF from: %s", m_hef_path.c_str());
                return;
            }
            LOGI("HEF loaded successfully from: %s", m_hef_path.c_str());

            // Configure network group
            auto configure_params_exp = m_vdevice->create_configure_params(hef_exp.value());
            if (!configure_params_exp) {
                LOGI("Failed to create configure params");
                return;
            }

            auto network_groups_exp = m_vdevice->configure(hef_exp.value(), configure_params_exp.value());
            if (!network_groups_exp) {
                LOGI("Failed to configure network groups");
                return;
            }

            if (network_groups_exp->size() != 1) {
                LOGI("Invalid number of network groups");
                return;
            }

            m_network_group = std::move(network_groups_exp->at(0));
            LOGI("Network group configured");

            // Create input vstreams
            auto input_vstream_params = m_network_group->make_input_vstream_params(false, HAILO_FORMAT_TYPE_AUTO, HAILO_DEFAULT_VSTREAM_TIMEOUT_MS, HAILO_DEFAULT_VSTREAM_QUEUE_SIZE);
            if (!input_vstream_params) {
                LOGI("Failed to make input vstream params");
                return;
            }

            auto input_vstreams_exp = m_network_group->create_input_vstreams(input_vstream_params.value());
            if (!input_vstreams_exp) {
                LOGI("Failed to create input vstreams");
                return;
            }
            m_input_vstreams = std::move(input_vstreams_exp.value());
            LOGI("Created %zu input vstreams", m_input_vstreams.size());

            // Create output vstreams
            auto output_vstream_params = m_network_group->make_output_vstream_params(false, HAILO_FORMAT_TYPE_AUTO, HAILO_DEFAULT_VSTREAM_TIMEOUT_MS, HAILO_DEFAULT_VSTREAM_QUEUE_SIZE);
            if (!output_vstream_params) {
                LOGI("Failed to make output vstream params");
                return;
            }

            auto output_vstreams_exp = m_network_group->create_output_vstreams(output_vstream_params.value());
            if (!output_vstreams_exp) {
                LOGI("Failed to create output vstreams");
                return;
            }
            m_output_vstreams = std::move(output_vstreams_exp.value());
            LOGI("Created %zu output vstreams", m_output_vstreams.size());

            // Allocate input/output buffers
            m_input_buffers.clear();
            for (auto &vstream : m_input_vstreams) {
                size_t frame_size = vstream.get_frame_size();
                m_input_buffers.emplace_back(frame_size);
                LOGI("Input buffer size: %zu", frame_size);
            }

            m_output_buffers.clear();
            for (auto &vstream : m_output_vstreams) {
                size_t frame_size = vstream.get_frame_size();
                m_output_buffers.emplace_back(frame_size);
                LOGI("Output buffer size: %zu", frame_size);
            }

            LOGI("Hailo initialization complete");
        } catch (const std::exception &e) {
            LOGI("Exception in init: %s", e.what());
        }
    }

    /**
     * @brief Perform inference on a camera frame
     *
     * This method handles the complete inference pipeline:
     * 1. Extract YUV_420_888 plane data from Java/Kotlin byte arrays
     * 2. Handle row strides and pixel strides (padding/interleaving)
     * 3. Convert YUV to RGB using OpenCV
     * 4. Flip image 180° to correct Raspberry Pi Camera v3 orientation
     * 5. Resize to 640×640 for YOLOv8 input
     * 6. Run inference on Hailo accelerator
     * 7. Post-process detections and draw bounding boxes
     * 8. Return annotated frame as RGB byte array
     *
     * @param env JNI environment pointer
     * @param thiz Java/Kotlin object reference
     * @param yPlane Y (luminance) plane data
     * @param uPlane U (chrominance blue) plane data
     * @param vPlane V (chrominance red) plane data
     * @param width Frame width in pixels
     * @param height Frame height in pixels
     * @param yRowStride Y plane row stride (may include padding)
     * @param uvRowStride UV plane row stride (may include padding)
     * @param uvPixelStride UV pixel stride (1=planar, 2=semi-planar/interleaved)
     * @return Annotated RGB frame as jbyteArray, or nullptr on error
     */
    jbyteArray infer(JNIEnv* env, jobject thiz,
                     jbyteArray yPlane, jbyteArray uPlane, jbyteArray vPlane,
                     jint width, jint height,
                     jint yRowStride, jint uvRowStride, jint uvPixelStride) {
        using namespace hailort;
        try {
            if (m_input_vstreams.empty() || m_output_vstreams.empty()) {
                LOGI("VStreams not initialized!");
                return nullptr;
            }

            // Get pointers to YUV plane data
            jbyte* yData = env->GetByteArrayElements(yPlane, nullptr);
            jbyte* uData = env->GetByteArrayElements(uPlane, nullptr);
            jbyte* vData = env->GetByteArrayElements(vPlane, nullptr);

            if (!yData || !uData || !vData) {
                LOGI("Failed to get YUV plane data");
                return nullptr;
            }

            LOGI("YUV plane data extracted, converting to RGB...");

            // Get actual buffer sizes from Java/Kotlin arrays
            jsize ySize = env->GetArrayLength(yPlane);
            jsize uSize = env->GetArrayLength(uPlane);
            jsize vSize = env->GetArrayLength(vPlane);

            LOGI("Buffer sizes: Y=%d, U=%d, V=%d, strides: Y=%d, UV=%d, pixelStride=%d",
                 ySize, uSize, vSize, yRowStride, uvRowStride, uvPixelStride);

            // Validate buffer sizes to prevent buffer overruns
            // Note: UV planes are half resolution (height/2) due to 4:2:0 subsampling
            int expectedYSize = yRowStride * height;
            int expectedUVSize = uvRowStride * (height / 2);

            if (ySize < expectedYSize || uSize < expectedUVSize || vSize < expectedUVSize) {
                LOGI("ERROR: Buffer size mismatch! Expected Y=%d, U=%d, V=%d",
                     expectedYSize, expectedUVSize, expectedUVSize);
                env->ReleaseByteArrayElements(yPlane, yData, JNI_ABORT);
                env->ReleaseByteArrayElements(uPlane, uData, JNI_ABORT);
                env->ReleaseByteArrayElements(vPlane, vData, JNI_ABORT);
                return nullptr;
            }

            // Copy Y plane to OpenCV Mat, handling row stride (padding between rows)
            cv::Mat yMat(height, width, CV_8UC1);
            for (int row = 0; row < height; row++) {
                memcpy(yMat.ptr(row), yData + row * yRowStride, width);
            }

            // Handle U and V planes based on pixel stride
            // YUV_420_888 can be either planar (I420) or semi-planar (NV12/NV21)
            cv::Mat uMat(height / 2, width / 2, CV_8UC1);
            cv::Mat vMat(height / 2, width / 2, CV_8UC1);

            if (uvPixelStride == 1) {
                // Planar format (I420) - U and V are separate contiguous planes
                // Layout: YYYYYYYY UUUU VVVV
                for (int row = 0; row < height / 2; row++) {
                    memcpy(uMat.ptr(row), uData + row * uvRowStride, width / 2);
                    memcpy(vMat.ptr(row), vData + row * uvRowStride, width / 2);
                }
            } else if (uvPixelStride == 2) {
                // Semi-planar format (NV12/NV21) - U and V are interleaved in the same buffer
                // When pixelStride=2, both uData and vData point to the same interleaved UV buffer
                // U values are at even indices (0, 2, 4...), V values are at odd indices (1, 3, 5...)
                // Layout: YYYYYYYY UVUVUVUV (NV12) or YYYYYYYY VUVUVUVU (NV21)
                for (int row = 0; row < height / 2; row++) {
                    uint8_t* uvRow = (uint8_t*)(uData + row * uvRowStride);
                    uint8_t* uRow = uMat.ptr(row);
                    uint8_t* vRow = vMat.ptr(row);

                    for (int col = 0; col < width / 2; col++) {
                        // De-interleave U and V components
                        uRow[col] = uvRow[col * 2];       // Even indices
                        vRow[col] = uvRow[col * 2 + 1];   // Odd indices
                    }
                }
            }

            LOGI("Created Y Mat: %dx%d, U Mat: %dx%d, V Mat: %dx%d",
                 yMat.cols, yMat.rows, uMat.cols, uMat.rows, vMat.cols, vMat.rows);

            // Convert YUV_420 to RGB using OpenCV
            // cvtColorTwoPlane() expects Y plane and an interleaved UV plane (NV12 format)
            // We need to interleave the separate U and V planes into a 2-channel matrix
            cv::Mat uvInterleaved(height / 2, width / 2, CV_8UC2);
            for (int row = 0; row < height / 2; row++) {
                uint8_t* dstRow = uvInterleaved.ptr(row);
                uint8_t* uRow = uMat.ptr(row);
                uint8_t* vRow = vMat.ptr(row);
                for (int col = 0; col < width / 2; col++) {
                    dstRow[col * 2] = uRow[col];       // U component
                    dstRow[col * 2 + 1] = vRow[col];   // V component
                }
            }

            // Perform YUV to RGB color space conversion
            cv::Mat rgbOriginal;
            cv::cvtColorTwoPlane(yMat, uvInterleaved, rgbOriginal, cv::COLOR_YUV2RGB_NV12);

            // Flip 180 degrees to fix upside-down orientation (Raspberry Pi Camera v3 specific)
            cv::Mat rgbFlipped;
            cv::flip(rgbOriginal, rgbFlipped, -1);  // -1 = flip both horizontally and vertically (180°)

            // Resize to 640×640 for YOLOv8 inference (model input size)
            cv::Mat rgbResized;
            cv::resize(rgbFlipped, rgbResized, cv::Size(640, 640), 0, 0, cv::INTER_LINEAR);

            // Copy preprocessed image to Hailo input buffer
            size_t expectedSize = 640 * 640 * 3;  // RGB image: 640×640×3 bytes
            if (m_input_buffers[0].size() != expectedSize) {
                LOGI("Input buffer size mismatch");
                env->ReleaseByteArrayElements(yPlane, yData, JNI_ABORT);
                env->ReleaseByteArrayElements(uPlane, uData, JNI_ABORT);
                env->ReleaseByteArrayElements(vPlane, vData, JNI_ABORT);
                return nullptr;
            }
            memcpy(m_input_buffers[0].data(), rgbResized.data, expectedSize);

            // Release YUV data - we're done with the input
            env->ReleaseByteArrayElements(yPlane, yData, JNI_ABORT);
            env->ReleaseByteArrayElements(uPlane, uData, JNI_ABORT);
            env->ReleaseByteArrayElements(vPlane, vData, JNI_ABORT);

            // Run inference - write input data to Hailo accelerator
            auto status = m_input_vstreams[0].write(
                MemoryView(m_input_buffers[0].data(), m_input_buffers[0].size()));
            if (HAILO_SUCCESS != status) {
                LOGI("Failed to write to input vstream");
                return nullptr;
            }

            // Read inference outputs from Hailo accelerator
            for (size_t i = 0; i < m_output_vstreams.size(); i++) {
                status = m_output_vstreams[i].read(
                    MemoryView(m_output_buffers[i].data(), m_output_buffers[i].size()));
                if (HAILO_SUCCESS != status) {
                    LOGI("Failed to read from output vstream");
                    return nullptr;
                }
            }

            // Prepare output data for post-processing (pair buffer with metadata)
            std::vector<std::pair<uint8_t*, hailo_vstream_info_t>> output_data;
            for (size_t i = 0; i < m_output_vstreams.size(); i++) {
                output_data.emplace_back(m_output_buffers[i].data(), m_output_vstreams[i].get_info());
            }

            // Post-process detections and draw bounding boxes on the original frame
            postprocessing(rgbFlipped, output_data, vis_params);

            // Return the processed frame with bounding boxes as RGB byte array
            size_t resultSize = width * height * 3;
            jbyteArray result = env->NewByteArray(resultSize);
            if (result == nullptr) {
                LOGI("Failed to allocate result");
                return nullptr;
            }
            env->SetByteArrayRegion(result, 0, resultSize, reinterpret_cast<jbyte*>(rgbFlipped.data));

            LOGI("Inference and postprocessing completed successfully");
            return result;
        } catch (const std::exception &e) {
            LOGI("Exception in infer: %s", e.what());
            return nullptr;
        }
    }

    /**
     * @brief Post-process inference results and draw bounding boxes
     *
     * This method:
     * 1. Parses NMS (Non-Maximum Suppression) output from the neural network
     * 2. Extracts detected objects with their bounding boxes, classes, and confidence scores
     * 3. Draws bounding boxes and labels on the frame
     *
     * @param frame_to_draw RGB frame to annotate with detections
     * @param output_data_and_infos Output buffers and metadata from Hailo inference
     * @param vis Visualization parameters (confidence threshold, line thickness, etc.)
     */
    void postprocessing(
            cv::Mat &frame_to_draw,
            const std::vector<std::pair<uint8_t*, hailo_vstream_info_t>> &output_data_and_infos,
            const VisualizationParams &vis)
    {
        const size_t class_count = 80;  // COCO dataset has 80 object classes
        auto bboxes = parse_nms_data(output_data_and_infos[0].first, class_count);

        draw_bounding_boxes(frame_to_draw, bboxes, vis);
    }
};

// Global instance of HailoInference class (initialized once, used for all inferences)
static HailoInference g_hailo_inference;

/**
 * @brief JNI wrapper for Hailo initialization
 *
 * Called once from Java/Kotlin MainActivity.hailo_init() to initialize the Hailo accelerator.
 * This loads the model from the provided path and prepares the accelerator for inference.
 *
 * @param env JNI environment pointer
 * @param thiz Java/Kotlin object reference (MainActivity instance)
 * @param hef_path Path to the HEF model file (from assets, copied to cache)
 */
extern "C" JNIEXPORT void JNICALL
Java_com_hailo_hailodetectionrpicam_MainActivity_hailo_1init(JNIEnv* env, jobject thiz, jstring hef_path) {
    g_hailo_inference.init(env, thiz, hef_path);
}

/**
 * @brief JNI wrapper for Hailo inference
 *
 * Called for each camera frame from Java MainActivity.hailo_infer().
 * This is a thin wrapper that delegates to HailoInference::infer() method.
 *
 * The method receives YUV_420_888 plane data from Android CameraX ImageAnalysis,
 * performs inference, and returns the annotated RGB frame.
 *
 * @param env JNI environment pointer
 * @param thiz Java object reference (MainActivity instance)
 * @param yPlane Y (luminance) plane as Java byte array
 * @param uPlane U (chrominance blue) plane as Java byte array
 * @param vPlane V (chrominance red) plane as Java byte array
 * @param width Frame width in pixels
 * @param height Frame height in pixels
 * @param yRowStride Y plane row stride (accounts for padding)
 * @param uvRowStride UV plane row stride (accounts for padding)
 * @param uvPixelStride UV pixel stride (1=planar, 2=interleaved)
 * @return RGB frame with bounding boxes as Java byte array
 */
extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_hailo_hailodetectionrpicam_MainActivity_hailo_1infer(
    JNIEnv* env, jobject thiz,
    jbyteArray yPlane, jbyteArray uPlane, jbyteArray vPlane,
    jint width, jint height,
    jint yRowStride, jint uvRowStride, jint uvPixelStride) {

    LOGI("hailo_infer called: %dx%d, yRowStride=%d, uvRowStride=%d, uvPixelStride=%d",
         width, height, yRowStride, uvRowStride, uvPixelStride);

    return g_hailo_inference.infer(env, thiz, yPlane, uPlane, vPlane,
                                   width, height, yRowStride, uvRowStride, uvPixelStride);
}
