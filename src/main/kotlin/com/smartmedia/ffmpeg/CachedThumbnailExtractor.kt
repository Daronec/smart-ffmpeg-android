package com.smartmedia.ffmpeg

import android.util.Log

/**
 * Thumbnail extractor with automatic caching support.
 * 
 * This class wraps SmartFfmpegBridge and adds transparent caching.
 * Thumbnails are automatically cached and retrieved from cache when available.
 * 
 * @param cache ThumbnailCache instance (default: singleton instance)
 * @param enableLogging Enable debug logging (default: false)
 */
class CachedThumbnailExtractor(
    private val cache: ThumbnailCache = ThumbnailCache.getInstance(),
    private val enableLogging: Boolean = false
) {
    
    companion object {
        private const val TAG = "CachedThumbnailExtractor"
        
        /** Singleton instance */
        @Volatile
        private var instance: CachedThumbnailExtractor? = null
        
        /**
         * Get or create singleton instance.
         * 
         * @return Singleton extractor instance
         */
        @JvmStatic
        fun getInstance(): CachedThumbnailExtractor {
            return instance ?: synchronized(this) {
                instance ?: CachedThumbnailExtractor().also { instance = it }
            }
        }
    }
    
    /**
     * Extract thumbnail with automatic caching.
     * 
     * This method first checks the cache. If thumbnail is found, it's returned
     * immediately. Otherwise, it's extracted using FFmpeg and cached for future use.
     * 
     * @param videoPath Path to video file
     * @param timeMs Timestamp in milliseconds
     * @param width Thumbnail width (0 = original)
     * @param height Thumbnail height (0 = original)
     * @param forceRefresh Force re-extraction even if cached (default: false)
     * @return Thumbnail data, or null on error
     */
    fun extractThumbnail(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int,
        forceRefresh: Boolean = false
    ): ByteArray? {
        val key = cache.getCacheKey(videoPath, timeMs, width, height)
        
        // Check cache first (unless force refresh)
        if (!forceRefresh) {
            val cached = cache.get(key)
            if (cached != null) {
                log("Cache HIT: $videoPath @ ${timeMs}ms (${width}x${height})")
                return cached
            }
            log("Cache MISS: $videoPath @ ${timeMs}ms (${width}x${height})")
        } else {
            log("Force refresh: $videoPath @ ${timeMs}ms (${width}x${height})")
        }
        
        // Extract thumbnail
        val thumbnail = SmartFfmpegBridge.extractThumbnail(
            videoPath, timeMs, width, height
        )
        
        // Cache result if successful
        if (thumbnail != null) {
            cache.put(key, thumbnail)
            log("Cached: $videoPath @ ${timeMs}ms (${width}x${height}), size=${thumbnail.size} bytes")
        } else {
            log("Extraction failed: $videoPath @ ${timeMs}ms (${width}x${height})")
        }
        
        return thumbnail
    }
    
    /**
     * Extract thumbnail with progress callback and automatic caching.
     * 
     * @param videoPath Path to video file
     * @param timeMs Timestamp in milliseconds
     * @param width Thumbnail width (0 = original)
     * @param height Thumbnail height (0 = original)
     * @param forceRefresh Force re-extraction even if cached (default: false)
     * @param progressCallback Progress callback (receives 1.0 immediately if cached)
     * @return Thumbnail data, or null on error
     */
    fun extractThumbnailWithProgress(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int,
        forceRefresh: Boolean = false,
        progressCallback: ThumbnailProgressCallback?
    ): ByteArray? {
        val key = cache.getCacheKey(videoPath, timeMs, width, height)
        
        // Check cache first (unless force refresh)
        if (!forceRefresh) {
            val cached = cache.get(key)
            if (cached != null) {
                log("Cache HIT: $videoPath @ ${timeMs}ms (${width}x${height})")
                // Report immediate completion for cached thumbnail
                progressCallback?.onProgress(1.0f)
                return cached
            }
            log("Cache MISS: $videoPath @ ${timeMs}ms (${width}x${height})")
        } else {
            log("Force refresh: $videoPath @ ${timeMs}ms (${width}x${height})")
        }
        
        // Extract thumbnail with progress
        val thumbnail = SmartFfmpegBridge.extractThumbnailWithProgress(
            videoPath, timeMs, width, height, progressCallback
        )
        
        // Cache result if successful
        if (thumbnail != null) {
            cache.put(key, thumbnail)
            log("Cached: $videoPath @ ${timeMs}ms (${width}x${height}), size=${thumbnail.size} bytes")
        } else {
            log("Extraction failed: $videoPath @ ${timeMs}ms (${width}x${height})")
        }
        
        return thumbnail
    }
    
    /**
     * Remove cached thumbnail.
     * 
     * @param videoPath Path to video file
     * @param timeMs Timestamp in milliseconds
     * @param width Thumbnail width
     * @param height Thumbnail height
     * @return true if thumbnail was cached and removed
     */
    fun removeCached(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int
    ): Boolean {
        val key = cache.getCacheKey(videoPath, timeMs, width, height)
        val removed = cache.remove(key)
        if (removed != null) {
            log("Removed from cache: $videoPath @ ${timeMs}ms (${width}x${height})")
        }
        return removed != null
    }
    
    /**
     * Remove all cached thumbnails for a video.
     * 
     * @param videoPath Path to video file
     * @return Number of thumbnails removed
     */
    fun removeVideo(videoPath: String): Int {
        val count = cache.removeVideo(videoPath)
        log("Removed $count thumbnails for: $videoPath")
        return count
    }
    
    /**
     * Clear all cached thumbnails.
     */
    fun clearCache() {
        cache.clear()
        log("Cache cleared")
    }
    
    /**
     * Get cache statistics.
     * 
     * @return CacheStats object
     */
    fun getCacheStats(): ThumbnailCache.CacheStats {
        return cache.getStats()
    }
    
    /**
     * Get current cache size.
     * 
     * @return Number of cached thumbnails
     */
    fun getCacheSize(): Int {
        return cache.size()
    }
    
    /**
     * Get maximum cache size.
     * 
     * @return Maximum number of thumbnails
     */
    fun getMaxCacheSize(): Int {
        return cache.maxSize()
    }
    
    /**
     * Reset cache statistics.
     */
    fun resetStats() {
        cache.resetStats()
        log("Statistics reset")
    }
    
    /**
     * Log message if logging is enabled.
     */
    private fun log(message: String) {
        if (enableLogging) {
            Log.d(TAG, message)
        }
    }
}
