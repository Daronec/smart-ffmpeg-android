# Thumbnail Caching Examples

This document provides examples of using the thumbnail caching feature in smart-ffmpeg-android.

## Overview

The caching layer provides:

- **Automatic caching** of extracted thumbnails
- **LRU eviction** policy for memory management
- **Statistics tracking** (hit rate, miss rate, etc.)
- **100% backward compatible** - existing code works unchanged
- **Zero overhead** when not used

## Table of Contents

1. [Basic Usage](#basic-usage)
2. [Singleton Pattern](#singleton-pattern)
3. [Custom Cache Configuration](#custom-cache-configuration)
4. [Progress Callbacks with Caching](#progress-callbacks-with-caching)
5. [Cache Management](#cache-management)
6. [Statistics Monitoring](#statistics-monitoring)
7. [Advanced Patterns](#advanced-patterns)

---

## Basic Usage

### Simple Cached Extraction (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

// Create extractor with default cache (50 items)
val extractor = CachedThumbnailExtractor()

// First call - extracts from video (cache miss)
val thumbnail1 = extractor.extractThumbnail(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240
)

// Second call - returns from cache instantly (cache hit)
val thumbnail2 = extractor.extractThumbnail(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240
)
```

### Simple Cached Extraction (Java)

```java
import com.smartmedia.ffmpeg.CachedThumbnailExtractor;

// Create extractor
CachedThumbnailExtractor extractor = new CachedThumbnailExtractor(
    ThumbnailCache.getInstance(),
    false  // disable logging
);

// Extract thumbnail (cached automatically)
byte[] thumbnail = extractor.extractThumbnail(
    "/sdcard/video.mp4",
    5000L,
    320,
    240,
    false  // forceRefresh
);
```

---

## Singleton Pattern

### Using Singleton Extractor (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

// Get singleton instance (shared across app)
val extractor = CachedThumbnailExtractor.getInstance()

// Use anywhere in your app
val thumbnail = extractor.extractThumbnail(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240
)
```

### Using Singleton Cache Directly (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.ThumbnailCache
import com.smartmedia.ffmpeg.SmartFfmpegBridge

// Get singleton cache
val cache = ThumbnailCache.getInstance()

// Manual cache check
val key = cache.getCacheKey("/sdcard/video.mp4", 5000, 320, 240)
var thumbnail = cache.get(key)

if (thumbnail == null) {
    // Cache miss - extract and cache
    thumbnail = SmartFfmpegBridge.extractThumbnail(
        "/sdcard/video.mp4", 5000, 320, 240
    )
    if (thumbnail != null) {
        cache.put(key, thumbnail)
    }
}
```

---

## Custom Cache Configuration

### Custom Cache Size (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.ThumbnailCache
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

// Create cache with custom size (100 items)
val cache = ThumbnailCache(maxSize = 100)

// Create extractor with custom cache
val extractor = CachedThumbnailExtractor(
    cache = cache,
    enableLogging = true  // enable debug logs
)

// Use extractor
val thumbnail = extractor.extractThumbnail(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240
)
```

### Per-Activity Cache (Kotlin)

```kotlin
class VideoActivity : AppCompatActivity() {

    // Activity-specific cache (cleared when activity destroyed)
    private val cache = ThumbnailCache(maxSize = 20)
    private val extractor = CachedThumbnailExtractor(cache)

    override fun onDestroy() {
        super.onDestroy()
        cache.clear()  // Free memory
    }

    fun loadThumbnail(videoPath: String) {
        val thumbnail = extractor.extractThumbnail(
            videoPath = videoPath,
            timeMs = 0,
            width = 160,
            height = 90
        )
        // Use thumbnail...
    }
}
```

---

## Progress Callbacks with Caching

### Cached Extraction with Progress (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// First call - shows progress from 0.0 to 1.0
val thumbnail1 = extractor.extractThumbnailWithProgress(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240,
    forceRefresh = false
) { progress ->
    println("Progress: ${(progress * 100).toInt()}%")
    // Updates: 0%, 10%, 20%, 30%, 40%, 60%, 80%, 100%
}

// Second call - immediately reports 100% (cache hit)
val thumbnail2 = extractor.extractThumbnailWithProgress(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240,
    forceRefresh = false
) { progress ->
    println("Progress: ${(progress * 100).toInt()}%")
    // Updates: 100% (instant)
}
```

### UI Progress Bar with Caching (Kotlin)

```kotlin
import android.widget.ProgressBar
import com.smartmedia.ffmpeg.CachedThumbnailExtractor
import kotlinx.coroutines.*

class ThumbnailLoader(private val progressBar: ProgressBar) {

    private val extractor = CachedThumbnailExtractor.getInstance()

    suspend fun loadThumbnail(videoPath: String): ByteArray? = withContext(Dispatchers.IO) {
        extractor.extractThumbnailWithProgress(
            videoPath = videoPath,
            timeMs = 0,
            width = 320,
            height = 240,
            forceRefresh = false
        ) { progress ->
            // Update UI on main thread
            withContext(Dispatchers.Main) {
                progressBar.progress = (progress * 100).toInt()
            }
        }
    }
}
```

---

## Cache Management

### Force Refresh (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// Force re-extraction (bypass cache)
val thumbnail = extractor.extractThumbnail(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240,
    forceRefresh = true  // Always extract, update cache
)
```

### Remove Specific Thumbnail (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// Remove specific thumbnail from cache
val removed = extractor.removeCached(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240
)

println("Removed: $removed")
```

### Remove All Thumbnails for Video (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// Remove all cached thumbnails for a video
// Useful when video is deleted or modified
val count = extractor.removeVideo("/sdcard/video.mp4")
println("Removed $count thumbnails")
```

### Clear Entire Cache (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// Clear all cached thumbnails
extractor.clearCache()
println("Cache cleared")
```

---

## Statistics Monitoring

### Basic Statistics (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// Extract some thumbnails...
extractor.extractThumbnail("/sdcard/video1.mp4", 0, 320, 240)
extractor.extractThumbnail("/sdcard/video1.mp4", 0, 320, 240)  // cache hit
extractor.extractThumbnail("/sdcard/video2.mp4", 0, 320, 240)

// Get statistics
val stats = extractor.getCacheStats()
println(stats)
// Output: CacheStats(size=2/50, hits=1, misses=2, hitRate=33.33%, puts=2, evictions=0)
```

### Detailed Statistics (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// Get detailed statistics
val stats = extractor.getCacheStats()

println("Cache size: ${stats.size}/${stats.maxSize}")
println("Hits: ${stats.hits}")
println("Misses: ${stats.misses}")
println("Hit rate: ${String.format("%.2f%%", stats.hitRate * 100)}")
println("Miss rate: ${String.format("%.2f%%", stats.missRate * 100)}")
println("Puts: ${stats.puts}")
println("Evictions: ${stats.evictions}")
```

### Reset Statistics (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

val extractor = CachedThumbnailExtractor()

// Reset statistics counters (keeps cached data)
extractor.resetStats()
```

---

## Advanced Patterns

### RecyclerView Adapter with Caching (Kotlin)

```kotlin
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import androidx.recyclerview.widget.RecyclerView
import com.smartmedia.ffmpeg.CachedThumbnailExtractor
import kotlinx.coroutines.*

class VideoAdapter(
    private val videos: List<String>
) : RecyclerView.Adapter<VideoAdapter.ViewHolder>() {

    private val extractor = CachedThumbnailExtractor.getInstance()
    private val scope = CoroutineScope(Dispatchers.Main + SupervisorJob())

    class ViewHolder(view: View) : RecyclerView.ViewHolder(view) {
        val thumbnail: ImageView = view.findViewById(R.id.thumbnail)
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): ViewHolder {
        val view = LayoutInflater.from(parent.context)
            .inflate(R.layout.video_item, parent, false)
        return ViewHolder(view)
    }

    override fun onBindViewHolder(holder: ViewHolder, position: Int) {
        val videoPath = videos[position]

        scope.launch {
            val thumbnail = withContext(Dispatchers.IO) {
                extractor.extractThumbnail(
                    videoPath = videoPath,
                    timeMs = 0,
                    width = 160,
                    height = 90
                )
            }

            if (thumbnail != null) {
                // Convert to Bitmap and display
                // ... bitmap conversion code ...
            }
        }
    }

    override fun getItemCount() = videos.size

    fun cleanup() {
        scope.cancel()
    }
}
```

### Preload Thumbnails (Kotlin)

```kotlin
import com.smartmedia.ffmpeg.CachedThumbnailExtractor
import kotlinx.coroutines.*

class ThumbnailPreloader {

    private val extractor = CachedThumbnailExtractor.getInstance()

    suspend fun preloadThumbnails(videoPaths: List<String>) = coroutineScope {
        videoPaths.map { videoPath ->
            async(Dispatchers.IO) {
                extractor.extractThumbnail(
                    videoPath = videoPath,
                    timeMs = 0,
                    width = 320,
                    height = 240
                )
            }
        }.awaitAll()
    }
}

// Usage
val preloader = ThumbnailPreloader()
lifecycleScope.launch {
    preloader.preloadThumbnails(listOf(
        "/sdcard/video1.mp4",
        "/sdcard/video2.mp4",
        "/sdcard/video3.mp4"
    ))
    println("Preloading complete")
}
```

### Memory-Aware Caching (Kotlin)

```kotlin
import android.app.ActivityManager
import android.content.Context
import com.smartmedia.ffmpeg.ThumbnailCache
import com.smartmedia.ffmpeg.CachedThumbnailExtractor

class AdaptiveThumbnailCache(context: Context) {

    private val cache: ThumbnailCache
    private val extractor: CachedThumbnailExtractor

    init {
        // Calculate cache size based on available memory
        val activityManager = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val memoryInfo = ActivityManager.MemoryInfo()
        activityManager.getMemoryInfo(memoryInfo)

        val maxCacheSize = when {
            memoryInfo.totalMem > 4_000_000_000 -> 100  // 4GB+ RAM
            memoryInfo.totalMem > 2_000_000_000 -> 50   // 2-4GB RAM
            else -> 25  // <2GB RAM
        }

        cache = ThumbnailCache(maxCacheSize)
        extractor = CachedThumbnailExtractor(cache, enableLogging = true)
    }

    fun extractThumbnail(videoPath: String, timeMs: Long, width: Int, height: Int): ByteArray? {
        return extractor.extractThumbnail(videoPath, timeMs, width, height)
    }
}
```

### Cache Warming on App Start (Kotlin)

```kotlin
import android.app.Application
import com.smartmedia.ffmpeg.CachedThumbnailExtractor
import kotlinx.coroutines.*

class MyApplication : Application() {

    override fun onCreate() {
        super.onCreate()

        // Warm up cache with recent videos
        GlobalScope.launch(Dispatchers.IO) {
            val extractor = CachedThumbnailExtractor.getInstance()
            val recentVideos = getRecentVideos()  // Your method

            recentVideos.forEach { videoPath ->
                extractor.extractThumbnail(
                    videoPath = videoPath,
                    timeMs = 0,
                    width = 160,
                    height = 90
                )
            }
        }
    }

    private fun getRecentVideos(): List<String> {
        // Return list of recently accessed videos
        return emptyList()
    }
}
```

---

## Performance Tips

1. **Use singleton pattern** for app-wide caching
2. **Adjust cache size** based on device memory
3. **Preload thumbnails** for better UX
4. **Monitor statistics** to tune cache size
5. **Clear cache** when memory is low
6. **Use forceRefresh** only when video changes

## See Also

- [PROGRESS_CALLBACK_EXAMPLES.md](PROGRESS_CALLBACK_EXAMPLES.md) - Progress callback examples
- [CACHE_CHANGELOG.md](CACHE_CHANGELOG.md) - Caching feature changelog
- [README.md](README.md) - Main documentation
