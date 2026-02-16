# Progress Callback Examples

## Overview

The `extractThumbnailWithProgress()` method provides real-time progress updates during thumbnail extraction. This is useful for:

- Showing progress bars to users
- Providing feedback during long operations
- Debugging extraction issues
- Monitoring performance

## Progress Stages

| Progress | Stage             | Description                    |
| -------- | ----------------- | ------------------------------ |
| 0.0      | Starting          | Operation initiated            |
| 0.1      | File opened       | Video file successfully opened |
| 0.2      | Stream info       | Stream information retrieved   |
| 0.3      | Codec initialized | Video codec initialized        |
| 0.4      | Seek completed    | Seeked to target timestamp     |
| 0.6      | Frame decoded     | Video frame decoded            |
| 0.8      | Color conversion  | Frame converted to RGBA        |
| 1.0      | Finished          | Thumbnail extraction complete  |

## Kotlin Examples

### Basic Usage

```kotlin
val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 180,
    progressCallback = { progress ->
        println("Progress: ${(progress * 100).toInt()}%")
    }
)
```

### With Progress Bar (Android)

```kotlin
import android.widget.ProgressBar

fun extractThumbnailWithUI(
    videoPath: String,
    progressBar: ProgressBar
) {
    lifecycleScope.launch(Dispatchers.IO) {
        val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
            videoPath = videoPath,
            timeMs = 5000,
            width = 320,
            height = 180,
            progressCallback = { progress ->
                withContext(Dispatchers.Main) {
                    progressBar.progress = (progress * 100).toInt()
                }
            }
        )

        withContext(Dispatchers.Main) {
            if (thumbnail != null) {
                // Display thumbnail
                imageView.setImageBitmap(convertToBitmap(thumbnail, 320, 180))
            }
        }
    }
}
```

### With Material Progress Indicator

```kotlin
import com.google.android.material.progressindicator.LinearProgressIndicator

fun extractWithMaterialProgress(
    videoPath: String,
    progressIndicator: LinearProgressIndicator
) {
    progressIndicator.show()

    lifecycleScope.launch(Dispatchers.IO) {
        val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
            videoPath = videoPath,
            timeMs = 5000,
            width = 320,
            height = 180,
            progressCallback = { progress ->
                withContext(Dispatchers.Main) {
                    progressIndicator.setProgressCompat(
                        (progress * 100).toInt(),
                        true // animated
                    )
                }
            }
        )

        withContext(Dispatchers.Main) {
            progressIndicator.hide()
            // Handle result
        }
    }
}
```

### With Detailed Logging

```kotlin
fun extractWithDetailedLogging(videoPath: String) {
    val startTime = System.currentTimeMillis()

    val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
        videoPath = videoPath,
        timeMs = 5000,
        width = 320,
        height = 180,
        progressCallback = { progress ->
            val elapsed = System.currentTimeMillis() - startTime
            val stage = when {
                progress < 0.1f -> "Opening file"
                progress < 0.2f -> "Reading stream info"
                progress < 0.3f -> "Initializing codec"
                progress < 0.4f -> "Seeking"
                progress < 0.6f -> "Decoding frame"
                progress < 0.8f -> "Converting colors"
                else -> "Finishing"
            }
            Log.d("Thumbnail", "[$elapsed ms] $stage: ${(progress * 100).toInt()}%")
        }
    )

    val totalTime = System.currentTimeMillis() - startTime
    Log.i("Thumbnail", "Extraction completed in $totalTime ms")
}
```

### With Custom Progress Dialog

```kotlin
class ThumbnailProgressDialog(context: Context) : AlertDialog(context) {
    private val progressBar: ProgressBar
    private val statusText: TextView

    init {
        val view = layoutInflater.inflate(R.layout.dialog_progress, null)
        progressBar = view.findViewById(R.id.progressBar)
        statusText = view.findViewById(R.id.statusText)
        setView(view)
        setCancelable(false)
    }

    fun updateProgress(progress: Float) {
        progressBar.progress = (progress * 100).toInt()
        statusText.text = when {
            progress < 0.1f -> "Opening video..."
            progress < 0.3f -> "Initializing..."
            progress < 0.6f -> "Decoding frame..."
            progress < 0.8f -> "Converting..."
            else -> "Almost done..."
        }
    }
}

// Usage:
fun extractWithDialog(videoPath: String) {
    val dialog = ThumbnailProgressDialog(this)
    dialog.show()

    lifecycleScope.launch(Dispatchers.IO) {
        val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
            videoPath = videoPath,
            timeMs = 5000,
            width = 320,
            height = 180,
            progressCallback = { progress ->
                withContext(Dispatchers.Main) {
                    dialog.updateProgress(progress)
                }
            }
        )

        withContext(Dispatchers.Main) {
            dialog.dismiss()
            // Handle result
        }
    }
}
```

### Without Progress Callback

```kotlin
// Progress callback is optional - pass null to disable
val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 180,
    progressCallback = null  // No progress reporting
)
```

## Java Examples

### Basic Usage (Java)

```java
byte[] thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
    "/sdcard/video.mp4",
    5000,
    320,
    180,
    progress -> {
        System.out.println("Progress: " + (int)(progress * 100) + "%");
    }
);
```

### With Progress Bar (Java)

```java
public void extractThumbnail(String videoPath, ProgressBar progressBar) {
    new Thread(() -> {
        byte[] thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
            videoPath,
            5000,
            320,
            180,
            progress -> {
                runOnUiThread(() -> {
                    progressBar.setProgress((int)(progress * 100));
                });
            }
        );

        runOnUiThread(() -> {
            if (thumbnail != null) {
                // Display thumbnail
            }
        });
    }).start();
}
```

## Performance Notes

- Progress callbacks are called from native thread
- Keep callback logic lightweight
- Use `withContext(Dispatchers.Main)` for UI updates
- Callbacks are optional - pass `null` to disable

## Error Handling

```kotlin
try {
    val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
        videoPath = videoPath,
        timeMs = 5000,
        width = 320,
        height = 180,
        progressCallback = { progress ->
            // Progress updates
        }
    )

    if (thumbnail == null) {
        Log.e("Thumbnail", "Extraction failed")
    }
} catch (e: Exception) {
    Log.e("Thumbnail", "Exception during extraction", e)
}
```

## Comparison with Original Method

| Feature            | extractThumbnail() | extractThumbnailWithProgress() |
| ------------------ | ------------------ | ------------------------------ |
| Progress reporting | ❌ No              | ✅ Yes                         |
| Performance        | Same               | Same                           |
| Memory usage       | Same               | Same                           |
| API complexity     | Simple             | Slightly more complex          |
| Use case           | Quick extraction   | Long operations, UI feedback   |

## Best Practices

1. **Always use coroutines/threads** - Don't call on main thread
2. **Update UI on main thread** - Use `withContext(Dispatchers.Main)`
3. **Keep callbacks fast** - Don't do heavy work in callback
4. **Handle null results** - Check if thumbnail is null
5. **Use null callback** - If you don't need progress updates

## Migration Guide

### Before (without progress):

```kotlin
val thumbnail = SmartFfmpegBridge.extractThumbnail(
    videoPath, timeMs, width, height
)
```

### After (with progress):

```kotlin
val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
    videoPath, timeMs, width, height,
    progressCallback = { progress ->
        // Handle progress
    }
)
```

### Or keep old behavior:

```kotlin
val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
    videoPath, timeMs, width, height,
    progressCallback = null  // Same as old method
)
```
