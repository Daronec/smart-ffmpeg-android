/**
 * @file ffmpeg_bridge.cpp
 * @brief FFmpeg JNI bridge for video thumbnail extraction and metadata retrieval
 * @author Smart FFmpeg Android
 * @version 1.0
 * @date 2026-02-16
 * 
 * This file provides JNI interface for extracting video thumbnails and retrieving
 * video metadata using FFmpeg library. All functions use C++ with extern "C" linkage
 * for JNI compatibility.
 */

#include <jni.h>
#include <string>
#include <android/log.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

/// Log tag for Android logging
#define LOG_TAG "SmartFFmpeg"
/// Info level logging macro
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
/// Error level logging macro
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/**
 * @brief Extracts a thumbnail from a video file at specified timestamp
 * 
 * This function opens a video file, seeks to the specified time position,
 * decodes a frame, and converts it to RGBA8888 format. The output can be
 * scaled to the requested dimensions.
 * 
 * @param env JNI environment pointer
 * @param clazz Java class reference (static method)
 * @param videoPath Path to the video file (UTF-8 encoded)
 * @param timeMs Target timestamp in milliseconds
 * @param width Output width in pixels (0 = use original width)
 * @param height Output height in pixels (0 = use original height)
 * 
 * @return jbyteArray containing RGBA8888 pixel data, or NULL on error
 * 
 * @note The returned byte array size is: width * height * 4 bytes
 * @note Uses AVSEEK_FLAG_BACKWARD for seeking (finds nearest keyframe before target)
 * @note Uses SWS_BILINEAR for scaling (good balance between speed and quality)
 * 
 * @warning This operation can be slow for large videos or high resolutions
 * @warning The function may return a frame slightly before the requested time
 * 
 * @see Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_getVideoDuration
 * @see Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_getVideoMetadata
 * 
 * @par Example:
 * @code
 * // Java/Kotlin usage:
 * val thumbnail = SmartFfmpegBridge.extractThumbnail(
 *     videoPath = "/path/to/video.mp4",
 *     timeMs = 5000,  // 5 seconds
 *     width = 320,
 *     height = 180
 * )
 * @endcode
 */
extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_extractThumbnail(
        JNIEnv* env,
        jclass clazz,
        jstring videoPath,
        jlong timeMs,
        jint width,
        jint height) {

    const char* path = env->GetStringUTFChars(videoPath, nullptr);
    LOGI("Extracting thumbnail from: %s at %lld ms", path, (long long)timeMs);

    AVFormatContext* formatContext = nullptr;
    AVCodecContext* codecContext = nullptr;
    AVFrame* frame = nullptr;
    AVFrame* frameRGBA = nullptr;
    AVPacket* packet = nullptr;
    struct SwsContext* swsContext = nullptr;
    jbyteArray result = nullptr;

    // Open video file
    if (avformat_open_input(&formatContext, path, nullptr, nullptr) != 0) {
        LOGE("Could not open video file");
        goto cleanup;
    }

    // Retrieve stream information
    if (avformat_find_stream_info(formatContext, nullptr) < 0) {
        LOGE("Could not find stream information");
        goto cleanup;
    }

    // Find video stream
    int videoStreamIndex = -1;
    for (unsigned int i = 0; i < formatContext->nb_streams; i++) {
        if (formatContext->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            videoStreamIndex = i;
            break;
        }
    }

    if (videoStreamIndex == -1) {
        LOGE("Could not find video stream");
        goto cleanup;
    }

    // Get codec parameters
    AVCodecParameters* codecParams = formatContext->streams[videoStreamIndex]->codecpar;
    const AVCodec* codec = avcodec_find_decoder(codecParams->codec_id);
    if (!codec) {
        LOGE("Unsupported codec");
        goto cleanup;
    }

    // Allocate codec context
    codecContext = avcodec_alloc_context3(codec);
    if (!codecContext) {
        LOGE("Could not allocate codec context");
        goto cleanup;
    }

    if (avcodec_parameters_to_context(codecContext, codecParams) < 0) {
        LOGE("Could not copy codec parameters");
        goto cleanup;
    }

    // Open codec
    if (avcodec_open2(codecContext, codec, nullptr) < 0) {
        LOGE("Could not open codec");
        goto cleanup;
    }

    // Seek to timestamp
    int64_t timestamp = (timeMs * AV_TIME_BASE) / 1000;
    if (av_seek_frame(formatContext, -1, timestamp, AVSEEK_FLAG_BACKWARD) < 0) {
        LOGE("Could not seek to timestamp");
    }

    // Allocate frames
    frame = av_frame_alloc();
    frameRGBA = av_frame_alloc();
    packet = av_packet_alloc();

    if (!frame || !frameRGBA || !packet) {
        LOGE("Could not allocate frames");
        goto cleanup;
    }

    // Calculate output dimensions
    int outWidth = width > 0 ? width : codecContext->width;
    int outHeight = height > 0 ? height : codecContext->height;

    // Allocate buffer for RGBA frame
    int numBytes = av_image_get_buffer_size(AV_PIX_FMT_RGBA, outWidth, outHeight, 1);
    uint8_t* buffer = (uint8_t*)av_malloc(numBytes * sizeof(uint8_t));

    av_image_fill_arrays(frameRGBA->data, frameRGBA->linesize, buffer,
                         AV_PIX_FMT_RGBA, outWidth, outHeight, 1);

    // Initialize SWS context for color conversion
    swsContext = sws_getContext(
            codecContext->width, codecContext->height, codecContext->pix_fmt,
            outWidth, outHeight, AV_PIX_FMT_RGBA,
            SWS_BILINEAR, nullptr, nullptr, nullptr);

    if (!swsContext) {
        LOGE("Could not initialize SWS context");
        av_free(buffer);
        goto cleanup;
    }

    // Read frames
    bool frameFound = false;
    while (av_read_frame(formatContext, packet) >= 0) {
        if (packet->stream_index == videoStreamIndex) {
            if (avcodec_send_packet(codecContext, packet) == 0) {
                if (avcodec_receive_frame(codecContext, frame) == 0) {
                    // Convert to RGBA
                    sws_scale(swsContext,
                              frame->data, frame->linesize, 0, codecContext->height,
                              frameRGBA->data, frameRGBA->linesize);

                    // Create Java byte array
                    result = env->NewByteArray(numBytes);
                    env->SetByteArrayRegion(result, 0, numBytes, (jbyte*)buffer);

                    frameFound = true;
                    av_packet_unref(packet);
                    break;
                }
            }
        }
        av_packet_unref(packet);
    }

    if (!frameFound) {
        LOGE("Could not find frame at specified time");
    }

    av_free(buffer);

cleanup:
    if (swsContext) sws_freeContext(swsContext);
    if (packet) av_packet_free(&packet);
    if (frameRGBA) av_frame_free(&frameRGBA);
    if (frame) av_frame_free(&frame);
    if (codecContext) avcodec_free_context(&codecContext);
    if (formatContext) avformat_close_input(&formatContext);
    env->ReleaseStringUTFChars(videoPath, path);

    return result;
}

/**
 * @brief Retrieves the duration of a video file
 * 
 * This function opens a video file and reads its duration from the container
 * metadata. This is a fast operation as it only reads the file header without
 * decoding any frames.
 * 
 * @param env JNI environment pointer
 * @param clazz Java class reference (static method)
 * @param videoPath Path to the video file (UTF-8 encoded)
 * 
 * @return Duration in milliseconds, or -1 on error
 * 
 * @note This is a lightweight operation (no frame decoding)
 * @note Duration is read from container metadata (formatContext->duration)
 * @note Some video formats may not have duration information
 * 
 * @warning Returns -1 if file cannot be opened or duration is unavailable
 * 
 * @see Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_getVideoMetadata
 * 
 * @par Example:
 * @code
 * // Java/Kotlin usage:
 * val durationMs = SmartFfmpegBridge.getVideoDuration("/path/to/video.mp4")
 * if (durationMs > 0) {
 *     println("Video duration: ${durationMs / 1000} seconds")
 * }
 * @endcode
 */
extern "C" JNIEXPORT jlong JNICALL
Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_getVideoDuration(
        JNIEnv* env,
        jclass clazz,
        jstring videoPath) {

    const char* path = env->GetStringUTFChars(videoPath, nullptr);
    AVFormatContext* formatContext = nullptr;
    jlong duration = -1;

    if (avformat_open_input(&formatContext, path, nullptr, nullptr) == 0) {
        if (avformat_find_stream_info(formatContext, nullptr) >= 0) {
            duration = (formatContext->duration * 1000) / AV_TIME_BASE;
        }
        avformat_close_input(&formatContext);
    }

    env->ReleaseStringUTFChars(videoPath, path);
    return duration;
}

/**
 * @brief Retrieves comprehensive metadata from a video file
 * 
 * This function extracts video metadata including dimensions, duration, and
 * codec information. The metadata is returned as a Java HashMap with String
 * keys and Object values.
 * 
 * @param env JNI environment pointer
 * @param clazz Java class reference (static method)
 * @param videoPath Path to the video file (UTF-8 encoded)
 * 
 * @return HashMap<String, Object> containing metadata, or NULL on error
 * 
 * @note Returned HashMap contains the following keys:
 *       - "width" (Integer): Video width in pixels
 *       - "height" (Integer): Video height in pixels
 *       - "duration" (Long): Video duration in milliseconds
 * 
 * @note This is a lightweight operation (no frame decoding)
 * @note Only returns metadata for the first video stream found
 * 
 * @warning Returns NULL if file cannot be opened or no video stream found
 * @warning HashMap values must be cast to appropriate types in Java/Kotlin
 * 
 * @see Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_getVideoDuration
 * 
 * @par Example:
 * @code
 * // Java/Kotlin usage:
 * val metadata = SmartFfmpegBridge.getVideoMetadata("/path/to/video.mp4")
 * if (metadata != null) {
 *     val width = metadata["width"] as Int
 *     val height = metadata["height"] as Int
 *     val duration = metadata["duration"] as Long
 *     println("Video: ${width}x${height}, ${duration}ms")
 * }
 * @endcode
 */
extern "C" JNIEXPORT jobject JNICALL
Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_getVideoMetadata(
        JNIEnv* env,
        jclass clazz,
        jstring videoPath) {

    const char* path = env->GetStringUTFChars(videoPath, nullptr);
    AVFormatContext* formatContext = nullptr;
    jobject result = nullptr;

    if (avformat_open_input(&formatContext, path, nullptr, nullptr) == 0) {
        if (avformat_find_stream_info(formatContext, nullptr) >= 0) {
            // Find video stream
            for (unsigned int i = 0; i < formatContext->nb_streams; i++) {
                if (formatContext->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
                    AVCodecParameters* codecParams = formatContext->streams[i]->codecpar;

                    // Create HashMap
                    jclass hashMapClass = env->FindClass("java/util/HashMap");
                    jmethodID hashMapInit = env->GetMethodID(hashMapClass, "<init>", "()V");
                    jmethodID hashMapPut = env->GetMethodID(hashMapClass, "put",
                        "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");

                    result = env->NewObject(hashMapClass, hashMapInit);

                    // Add metadata
                    jclass integerClass = env->FindClass("java/lang/Integer");
                    jmethodID integerInit = env->GetMethodID(integerClass, "<init>", "(I)V");

                    jclass longClass = env->FindClass("java/lang/Long");
                    jmethodID longInit = env->GetMethodID(longClass, "<init>", "(J)V");

                    // Width
                    env->CallObjectMethod(result, hashMapPut,
                        env->NewStringUTF("width"),
                        env->NewObject(integerClass, integerInit, codecParams->width));

                    // Height
                    env->CallObjectMethod(result, hashMapPut,
                        env->NewStringUTF("height"),
                        env->NewObject(integerClass, integerInit, codecParams->height));

                    // Duration
                    jlong duration = (formatContext->duration * 1000) / AV_TIME_BASE;
                    env->CallObjectMethod(result, hashMapPut,
                        env->NewStringUTF("duration"),
                        env->NewObject(longClass, longInit, duration));

                    break;
                }
            }
        }
        avformat_close_input(&formatContext);
    }

    env->ReleaseStringUTFChars(videoPath, path);
    return result;
}

/**
 * @brief Returns the FFmpeg library version string
 * 
 * This function returns the version information of the linked FFmpeg library.
 * Useful for debugging and compatibility checking.
 * 
 * @param env JNI environment pointer
 * @param clazz Java class reference (static method)
 * 
 * @return String containing FFmpeg version (e.g., "4.4.2-0-g58a0c9a")
 * 
 * @note This is a very lightweight operation
 * @note Version string format: "major.minor.micro-build-commit"
 * 
 * @see av_version_info() from libavutil
 * 
 * @par Example:
 * @code
 * // Java/Kotlin usage:
 * val version = SmartFfmpegBridge.getFFmpegVersion()
 * println("FFmpeg version: $version")
 * @endcode
 */
extern "C" JNIEXPORT jstring JNICALL
Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_getFFmpegVersion(
        JNIEnv* env,
        jclass clazz) {
    return env->NewStringUTF(av_version_info());
}


/**
 * @brief Helper function to report progress to Java callback
 * 
 * @param env JNI environment pointer
 * @param callback Java callback object (can be NULL)
 * @param progress Progress value (0.0 to 1.0)
 */
static void reportProgress(JNIEnv* env, jobject callback, float progress) {
    if (callback == nullptr) {
        return;
    }
    
    jclass callbackClass = env->GetObjectClass(callback);
    if (callbackClass == nullptr) {
        LOGE("Failed to get callback class");
        return;
    }
    
    jmethodID onProgressMethod = env->GetMethodID(callbackClass, "onProgress", "(F)V");
    if (onProgressMethod == nullptr) {
        LOGE("Failed to find onProgress method");
        env->DeleteLocalRef(callbackClass);
        return;
    }
    
    env->CallVoidMethod(callback, onProgressMethod, progress);
    
    // Check for exceptions
    if (env->ExceptionCheck()) {
        LOGE("Exception occurred in progress callback");
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    
    env->DeleteLocalRef(callbackClass);
}

/**
 * @brief Extracts a thumbnail with progress reporting support
 * 
 * This is an enhanced version of extractThumbnail that reports progress
 * through a callback interface. Progress is reported at key stages:
 * - 0.0: Starting
 * - 0.1: File opened
 * - 0.2: Stream info retrieved
 * - 0.3: Codec initialized
 * - 0.4: Seek completed
 * - 0.6: Frame decoded
 * - 0.8: Color conversion completed
 * - 1.0: Finished
 * 
 * @param env JNI environment pointer
 * @param clazz Java class reference (static method)
 * @param videoPath Path to the video file (UTF-8 encoded)
 * @param timeMs Target timestamp in milliseconds
 * @param width Output width in pixels (0 = use original width)
 * @param height Output height in pixels (0 = use original height)
 * @param progressCallback Java callback object implementing onProgress(float) method (can be NULL)
 * 
 * @return jbyteArray containing RGBA8888 pixel data, or NULL on error
 * 
 * @note Progress callback signature: void onProgress(float progress)
 * @note Progress values are always between 0.0 and 1.0
 * @note If callback throws exception, it will be caught and logged
 * @note Callback can be NULL to disable progress reporting
 * 
 * @warning Progress callback is called from native thread
 * @warning Callback should be thread-safe and fast
 * 
 * @see Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_extractThumbnail
 * 
 * @par Example:
 * @code
 * // Kotlin usage:
 * val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
 *     videoPath = "/path/to/video.mp4",
 *     timeMs = 5000,
 *     width = 320,
 *     height = 180,
 *     progressCallback = object : ThumbnailProgressCallback {
 *         override fun onProgress(progress: Float) {
 *             println("Progress: ${(progress * 100).toInt()}%")
 *         }
 *     }
 * )
 * @endcode
 */
extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_smartmedia_ffmpeg_SmartFfmpegBridge_extractThumbnailWithProgress(
        JNIEnv* env,
        jclass clazz,
        jstring videoPath,
        jlong timeMs,
        jint width,
        jint height,
        jobject progressCallback) {

    const char* path = env->GetStringUTFChars(videoPath, nullptr);
    LOGI("Extracting thumbnail with progress from: %s at %lld ms", path, (long long)timeMs);

    // Report start
    reportProgress(env, progressCallback, 0.0f);

    AVFormatContext* formatContext = nullptr;
    AVCodecContext* codecContext = nullptr;
    AVFrame* frame = nullptr;
    AVFrame* frameRGBA = nullptr;
    AVPacket* packet = nullptr;
    struct SwsContext* swsContext = nullptr;
    jbyteArray result = nullptr;

    // Open video file
    if (avformat_open_input(&formatContext, path, nullptr, nullptr) != 0) {
        LOGE("Could not open video file");
        goto cleanup;
    }
    reportProgress(env, progressCallback, 0.1f);

    // Retrieve stream information
    if (avformat_find_stream_info(formatContext, nullptr) < 0) {
        LOGE("Could not find stream information");
        goto cleanup;
    }
    reportProgress(env, progressCallback, 0.2f);

    // Find video stream
    int videoStreamIndex = -1;
    for (unsigned int i = 0; i < formatContext->nb_streams; i++) {
        if (formatContext->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            videoStreamIndex = i;
            break;
        }
    }

    if (videoStreamIndex == -1) {
        LOGE("Could not find video stream");
        goto cleanup;
    }

    // Get codec parameters
    AVCodecParameters* codecParams = formatContext->streams[videoStreamIndex]->codecpar;
    const AVCodec* codec = avcodec_find_decoder(codecParams->codec_id);
    if (!codec) {
        LOGE("Unsupported codec");
        goto cleanup;
    }

    // Allocate codec context
    codecContext = avcodec_alloc_context3(codec);
    if (!codecContext) {
        LOGE("Could not allocate codec context");
        goto cleanup;
    }

    if (avcodec_parameters_to_context(codecContext, codecParams) < 0) {
        LOGE("Could not copy codec parameters");
        goto cleanup;
    }

    // Open codec
    if (avcodec_open2(codecContext, codec, nullptr) < 0) {
        LOGE("Could not open codec");
        goto cleanup;
    }
    reportProgress(env, progressCallback, 0.3f);

    // Seek to timestamp
    int64_t timestamp = (timeMs * AV_TIME_BASE) / 1000;
    if (av_seek_frame(formatContext, -1, timestamp, AVSEEK_FLAG_BACKWARD) < 0) {
        LOGE("Could not seek to timestamp");
    }
    reportProgress(env, progressCallback, 0.4f);

    // Allocate frames
    frame = av_frame_alloc();
    frameRGBA = av_frame_alloc();
    packet = av_packet_alloc();

    if (!frame || !frameRGBA || !packet) {
        LOGE("Could not allocate frames");
        goto cleanup;
    }

    // Calculate output dimensions
    int outWidth = width > 0 ? width : codecContext->width;
    int outHeight = height > 0 ? height : codecContext->height;

    // Allocate buffer for RGBA frame
    int numBytes = av_image_get_buffer_size(AV_PIX_FMT_RGBA, outWidth, outHeight, 1);
    uint8_t* buffer = (uint8_t*)av_malloc(numBytes * sizeof(uint8_t));

    av_image_fill_arrays(frameRGBA->data, frameRGBA->linesize, buffer,
                         AV_PIX_FMT_RGBA, outWidth, outHeight, 1);

    // Initialize SWS context for color conversion
    swsContext = sws_getContext(
            codecContext->width, codecContext->height, codecContext->pix_fmt,
            outWidth, outHeight, AV_PIX_FMT_RGBA,
            SWS_BILINEAR, nullptr, nullptr, nullptr);

    if (!swsContext) {
        LOGE("Could not initialize SWS context");
        av_free(buffer);
        goto cleanup;
    }
    reportProgress(env, progressCallback, 0.5f);

    // Read frames
    bool frameFound = false;
    while (av_read_frame(formatContext, packet) >= 0) {
        if (packet->stream_index == videoStreamIndex) {
            if (avcodec_send_packet(codecContext, packet) == 0) {
                if (avcodec_receive_frame(codecContext, frame) == 0) {
                    reportProgress(env, progressCallback, 0.6f);
                    
                    // Convert to RGBA
                    sws_scale(swsContext,
                              frame->data, frame->linesize, 0, codecContext->height,
                              frameRGBA->data, frameRGBA->linesize);
                    
                    reportProgress(env, progressCallback, 0.8f);

                    // Create Java byte array
                    result = env->NewByteArray(numBytes);
                    env->SetByteArrayRegion(result, 0, numBytes, (jbyte*)buffer);

                    frameFound = true;
                    av_packet_unref(packet);
                    break;
                }
            }
        }
        av_packet_unref(packet);
    }

    if (!frameFound) {
        LOGE("Could not find frame at specified time");
    }

    av_free(buffer);

cleanup:
    if (swsContext) sws_freeContext(swsContext);
    if (packet) av_packet_free(&packet);
    if (frameRGBA) av_frame_free(&frameRGBA);
    if (frame) av_frame_free(&frame);
    if (codecContext) avcodec_free_context(&codecContext);
    if (formatContext) avformat_close_input(&formatContext);
    env->ReleaseStringUTFChars(videoPath, path);

    // Report completion
    if (result != nullptr) {
        reportProgress(env, progressCallback, 1.0f);
        LOGI("Thumbnail extraction completed successfully");
    }

    return result;
}
