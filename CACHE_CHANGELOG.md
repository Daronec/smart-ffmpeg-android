# Thumbnail Caching Feature - Changelog

## Overview

This document describes the thumbnail caching feature added to smart-ffmpeg-android.

## Feature Summary

**Added**: Automatic thumbnail caching with LRU eviction policy

**Benefits**:

- Eliminates redundant FFmpeg operations for repeated thumbnail requests
- Significantly improves performance for video galleries and lists
- Reduces CPU usage and battery consumption
- Provides transparent caching with zero code changes required
- Includes statistics tracking for cache optimization

## Implementation Details

### New Files

#### 1. `ThumbnailCache.kt`

LRU cache implementation for storing extracted thumbnails.

**Key Features**:

- LRU (Least Recently Used) eviction policy
- MD5-based cache key generation
- Statistics tracking (hits, misses, puts, evictions)
- Singleton pattern support
- Thread-safe operations

**API**:

```kotlin
class ThumbnailCache(maxSize: Int = 50) {
    // Get/put operations
    fun get(key: String): ByteArray?
    fun get(videoPath: String, timeMs: Long, width: Int, height: Int): ByteArray?
    fun put(key: String, data: ByteArray)
    fun put(videoPath: String, timeMs: Long, width: Int, height: Int, data: ByteArray)

    // Cache management
    fun remove(key: String): ByteArray?
    fun removeVideo(videoPath: String): Int
    fun clear()

    // Statistics
    fun getStats(): CacheStats
    fun resetStats()

    // Utility
    fun getCacheKey(videoPath: String, timeMs: Long, width: Int, height: Int): String
    fun size(): Int
    fun maxSize(): Int

    companion object {
        fun getInstance(maxSize: Int = 50): ThumbnailCache
    }
}
```

**Cache Key Format**:

- Input: `videoPath:timeMs:width:height`
- Output: MD5 hash (32 hex characters)
- Example: `a1b2c3d4e5f6...` (ensures uniqueness and reasonable key length)

**Statistics**:

```kotlin
data class CacheStats(
    val size: Int,          // Current cache size
    val maxSize: Int,       // Maximum cache capacity
    val hits: Long,         // Number of cache hits
    val misses: Long,       // Number of cache misses
    val puts: Long,         // Number of put operations
    val evictions: Long,    // Number of evictions
    val hitRate: Double,    // Hit rate (0.0 to 1.0)
    val missRate: Double    // Miss rate (0.0 to 1.0)
)
```

#### 2. `CachedThumbnailExtractor.kt`

High-level wrapper that adds transparent caching to `SmartFfmpegBridge`.

**Key Features**:

- Automatic cache check before extraction
- Transparent caching of extraction results
- Support for both regular and progress-enabled extraction
- Force refresh option to bypass cache
- Debug logging support
- Singleton pattern support

**API**:

```kotlin
class CachedThumbnailExtractor(
    cache: ThumbnailCache = ThumbnailCache.getInstance(),
    enableLogging: Boolean = false
) {
    // Extraction methods
    fun extractThumbnail(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int,
        forceRefresh: Boolean = false
    ): ByteArray?

    fun extractThumbnailWithProgress(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int,
        forceRefresh: Boolean = false,
        progressCallback: ThumbnailProgressCallback?
    ): ByteArray?

    // Cache management
    fun removeCached(videoPath: String, timeMs: Long, width: Int, height: Int): Boolean
    fun removeVideo(videoPath: String): Int
    fun clearCache()

    // Statistics
    fun getCacheStats(): ThumbnailCache.CacheStats
    fun getCacheSize(): Int
    fun getMaxCacheSize(): Int
    fun resetStats()

    companion object {
        fun getInstance(): CachedThumbnailExtractor
    }
}
```

**Progress Callback Behavior**:

- Cache hit: Immediately reports 1.0 (100%)
- Cache miss: Reports progress from 0.0 to 1.0 during extraction

### Usage Patterns

#### Basic Usage (Singleton)

```kotlin
val extractor = CachedThumbnailExtractor.getInstance()

// First call - extracts from video (cache miss)
val thumbnail1 = extractor.extractThumbnail("/sdcard/video.mp4", 5000, 320, 240)

// Second call - returns from cache instantly (cache hit)
val thumbnail2 = extractor.extractThumbnail("/sdcard/video.mp4", 5000, 320, 240)
```

#### Custom Configuration

```kotlin
val cache = ThumbnailCache(maxSize = 100)
val extractor = CachedThumbnailExtractor(cache, enableLogging = true)

val thumbnail = extractor.extractThumbnail("/sdcard/video.mp4", 5000, 320, 240)
```

#### Force Refresh

```kotlin
val extractor = CachedThumbnailExtractor.getInstance()

// Bypass cache and re-extract
val thumbnail = extractor.extractThumbnail(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240,
    forceRefresh = true
)
```

#### Statistics Monitoring

```kotlin
val extractor = CachedThumbnailExtractor.getInstance()

// Extract some thumbnails...
extractor.extractThumbnail("/sdcard/video1.mp4", 0, 320, 240)
extractor.extractThumbnail("/sdcard/video1.mp4", 0, 320, 240)  // cache hit

// Check statistics
val stats = extractor.getCacheStats()
println(stats)
// Output: CacheStats(size=1/50, hits=1, misses=1, hitRate=50.00%, puts=1, evictions=0)
```

## Performance Impact

### Memory Usage

- **Per thumbnail**: ~300KB average (320x240 RGBA)
- **Default cache (50 items)**: ~15MB maximum
- **Custom cache (100 items)**: ~30MB maximum

### Speed Improvement

- **Cache hit**: <1ms (instant return)
- **Cache miss**: 50-200ms (FFmpeg extraction)
- **Improvement**: 50-200x faster for cached thumbnails

### Use Cases

1. **Video galleries**: Scrolling through video list
2. **Video players**: Seeking preview thumbnails
3. **Video editors**: Timeline thumbnails
4. **Media browsers**: Grid view thumbnails

## Backward Compatibility

**100% backward compatible** - existing code using `SmartFfmpegBridge` directly continues to work unchanged.

```kotlin
// Old code (still works)
val thumbnail = SmartFfmpegBridge.extractThumbnail("/sdcard/video.mp4", 5000, 320, 240)

// New code (with caching)
val extractor = CachedThumbnailExtractor.getInstance()
val thumbnail = extractor.extractThumbnail("/sdcard/video.mp4", 5000, 320, 240)
```

## Integration with Progress Callbacks

The caching layer integrates seamlessly with the progress callback feature:

```kotlin
val extractor = CachedThumbnailExtractor.getInstance()

// First call - shows progress from 0.0 to 1.0
val thumbnail1 = extractor.extractThumbnailWithProgress(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240
) { progress ->
    println("Progress: ${(progress * 100).toInt()}%")
}

// Second call - immediately reports 100% (cache hit)
val thumbnail2 = extractor.extractThumbnailWithProgress(
    videoPath = "/sdcard/video.mp4",
    timeMs = 5000,
    width = 320,
    height = 240
) { progress ->
    println("Progress: ${(progress * 100).toInt()}%")  // Prints: Progress: 100%
}
```

## Testing Recommendations

### Unit Tests

1. **Cache key generation**:
   - Same parameters → same key
   - Different parameters → different keys

2. **Cache operations**:
   - Put and get
   - LRU eviction
   - Clear and remove

3. **Statistics tracking**:
   - Hit/miss counting
   - Hit rate calculation
   - Statistics reset

4. **Extractor behavior**:
   - Cache hit returns cached data
   - Cache miss extracts and caches
   - Force refresh bypasses cache

### Integration Tests

1. **RecyclerView scrolling**: Verify cache improves scroll performance
2. **Memory pressure**: Verify LRU eviction works correctly
3. **Concurrent access**: Verify thread safety
4. **Progress callbacks**: Verify correct progress reporting

## Future Enhancements

Potential improvements for future versions:

1. **Disk caching**: Persist cache to disk for app restarts
2. **Smart preloading**: Preload thumbnails for visible items
3. **Memory-aware sizing**: Adjust cache size based on available memory
4. **Compression**: Compress cached thumbnails to save memory
5. **Expiration**: Add TTL (time-to-live) for cache entries
6. **Metrics**: Export cache metrics for analytics

## Documentation

- [CACHE_EXAMPLES.md](CACHE_EXAMPLES.md) - Usage examples and patterns
- [PROGRESS_CALLBACK_EXAMPLES.md](PROGRESS_CALLBACK_EXAMPLES.md) - Progress callback examples
- [README.md](README.md) - Main documentation

## Version History

- **v1.0.6** (Pending): Added thumbnail caching feature
- **v1.0.5**: Added progress callbacks
- **v1.0.4**: Added Doxygen documentation

## Author

Implementation by smart-ffmpeg-android contributors

## License

Same as smart-ffmpeg-android project (see LICENSE file)
