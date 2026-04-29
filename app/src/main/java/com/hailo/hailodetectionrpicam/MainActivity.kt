package com.hailo.hailodetectionrpicam

import android.Manifest
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.os.Bundle
import android.util.Log
import android.util.Size
import android.widget.ImageView
import androidx.appcompat.app.AppCompatActivity
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import java.io.File
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

class MainActivity : AppCompatActivity() {
    private lateinit var imageView: ImageView
    private lateinit var cameraExecutor: ExecutorService
    private lateinit var hefFilePath: String

    companion object {
        private const val TAG = "HailoDetectionRpicam"
        private const val REQUEST_CODE_PERMISSIONS = 10
        private val REQUIRED_PERMISSIONS = arrayOf(Manifest.permission.CAMERA)
        private const val MODEL_NAME = "yolov8s.hef"  // Change this to match your HEF file name
    }

    // Native JNI methods
    external fun hailo_init(hefPath: String)
    external fun hailo_infer(yPlane: ByteArray, uPlane: ByteArray, vPlane: ByteArray,
                             width: Int, height: Int,
                             yRowStride: Int, uvRowStride: Int, uvPixelStride: Int): ByteArray?

    init {
        System.loadLibrary("hailo-native-lib")
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        imageView = ImageView(this)
        imageView.scaleType = ImageView.ScaleType.FIT_CENTER
        setContentView(imageView)
        cameraExecutor = Executors.newSingleThreadExecutor()

        // Copy HEF file from assets to cache and initialize Hailo
        try {
            hefFilePath = copyAssetToCache(MODEL_NAME)
            Log.i(TAG, "HEF file copied to: $hefFilePath")
            hailo_init(hefFilePath)
            Log.i(TAG, "Hailo initialized successfully")
        } catch (e: Exception) {
            Log.e(TAG, "Failed to initialize Hailo", e)
            finish()
            return
        }

        if (allPermissionsGranted()) {
            startCamera()
        } else {
            ActivityCompat.requestPermissions(this, REQUIRED_PERMISSIONS, REQUEST_CODE_PERMISSIONS)
        }
    }

    /**
     * Copies a file from assets to app's cache directory
     * @param assetName Name of the file in assets/models folder
     * @return Absolute path to the copied file
     */
    private fun copyAssetToCache(assetName: String): String {
        val cacheFile = File(cacheDir, assetName)

        // Only copy if file doesn't exist or check if we should update it
        if (!cacheFile.exists()) {
            try {
                assets.open("models/$assetName").use { input ->
                    cacheFile.outputStream().use { output ->
                        input.copyTo(output)
                    }
                }
                Log.i(TAG, "Copied $assetName to ${cacheFile.absolutePath} (${cacheFile.length()} bytes)")
            } catch (e: Exception) {
                Log.e(TAG, "Failed to copy asset $assetName", e)
                throw e
            }
        } else {
            Log.i(TAG, "Using cached $assetName at ${cacheFile.absolutePath} (${cacheFile.length()} bytes)")
        }

        return cacheFile.absolutePath
    }

    private fun startCamera() {
        val cameraProviderFuture = ProcessCameraProvider.getInstance(this)
        cameraProviderFuture.addListener({
            try {
                val cameraProvider = cameraProviderFuture.get()

                // Use ONLY ImageAnalysis (no Preview) - avoids buffer conflict with RPi Camera v3
                val imageAnalysis = ImageAnalysis.Builder()
                    .setTargetResolution(Size(1280, 720))
                    .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                    .build()

                imageAnalysis.setAnalyzer(cameraExecutor) { imageProxy ->
                    try {
                        // Get dimensions and stride values BEFORE closing
                        val width = imageProxy.width
                        val height = imageProxy.height

                        // Extract YUV planes info
                        val yPlane = imageProxy.planes[0]
                        val uPlane = imageProxy.planes[1]
                        val vPlane = imageProxy.planes[2]

                        // Get stride values BEFORE closing
                        val yRowStride = yPlane.rowStride
                        val uvRowStride = uPlane.rowStride
                        val uvPixelStride = uPlane.pixelStride

                        // Copy plane data to byte arrays with proper buffer positioning
                        val yBuffer = yPlane.buffer
                        val uBuffer = uPlane.buffer
                        val vBuffer = vPlane.buffer

                        // Rewind buffers to ensure we read from the beginning
                        yBuffer.rewind()
                        uBuffer.rewind()
                        vBuffer.rewind()

                        // Calculate actual buffer sizes (accounting for stride)
                        val ySize = yRowStride * height
                        val uvSize = uvRowStride * (height / 2)

                        val yBytes = ByteArray(ySize)
                        val uBytes = ByteArray(uvSize)
                        val vBytes = ByteArray(uvSize)

                        // Copy with limit checking to avoid buffer overflow
                        yBuffer.get(yBytes, 0, minOf(ySize, yBuffer.remaining()))
                        uBuffer.get(uBytes, 0, minOf(uvSize, uBuffer.remaining()))
                        vBuffer.get(vBytes, 0, minOf(uvSize, vBuffer.remaining()))

                        // Close image immediately after copying all data
                        imageProxy.close()

                        // Pass to JNI for pre-processing and inference
                        val processedData = hailo_infer(
                            yBytes, uBytes, vBytes,
                            width, height,
                            yRowStride, uvRowStride, uvPixelStride
                        )

                        // Convert to bitmap and pass to UI thread for display
                        if (processedData != null && processedData.size == width * height * 3) {
                            val bitmap = rgbToBitmap(processedData, width, height)
                            runOnUiThread {
                                imageView.setImageBitmap(bitmap)
                            }
                        }
                    } catch (e: Exception) {
                        Log.e(TAG, "Frame error", e)
                        imageProxy.close()
                    }
                }

                val cameraSelector = CameraSelector.DEFAULT_BACK_CAMERA
                cameraProvider.unbindAll()
                cameraProvider.bindToLifecycle(this, cameraSelector, imageAnalysis)
                Log.i(TAG, "Camera started")
            } catch (e: Exception) {
                Log.e(TAG, "Camera failed", e)
            }
        }, ContextCompat.getMainExecutor(this))
    }

    private fun rgbToBitmap(rgbData: ByteArray, width: Int, height: Int): Bitmap {
        val pixels = IntArray(width * height)
        for (i in pixels.indices) {
            val r = rgbData[i * 3].toInt() and 0xFF
            val g = rgbData[i * 3 + 1].toInt() and 0xFF
            val b = rgbData[i * 3 + 2].toInt() and 0xFF
            pixels[i] = (0xFF shl 24) or (r shl 16) or (g shl 8) or b
        }
        return Bitmap.createBitmap(pixels, width, height, Bitmap.Config.ARGB_8888)
    }

    private fun allPermissionsGranted() = REQUIRED_PERMISSIONS.all {
        ContextCompat.checkSelfPermission(baseContext, it) == PackageManager.PERMISSION_GRANTED
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == REQUEST_CODE_PERMISSIONS) {
            if (allPermissionsGranted()) startCamera() else finish()
        }
    }

    override fun onDestroy() {
        super.onDestroy()
        cameraExecutor.shutdown()
    }
}

