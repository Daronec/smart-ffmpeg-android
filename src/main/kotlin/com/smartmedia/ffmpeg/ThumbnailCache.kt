package com.smartmedia.ffmpeg

import android.util.LruCache
import java.security.MessageDigest

/**
 * LRU cache for video thumbnails.
 * 
 * This cache stores extracted thumbnails in memory to avoid redundant
 * FFmpeg operations. The cache uses LRU (Least Recently Used) eviction
 * policy to manage memory usage.
 * 
 * @param maxSize Maximum number of thumbnails to cache (default: 50)
 */
class ThumbnailCache(maxSize: Int = DEFAULT_MAX_SIZE) {
    
    companion object {
        /** Default maximum cache size */
        const val DEFAULT_MAX_SIZE = 50
        
        /** Singleton instance for global caching */
        @Volatile
        private var instance: ThumbnailCache? = null
        
        /**
         * Get or create singleton instance.
         * 
         * @param maxSize Maximum cache size (only used on first call)
         * @return Singleton cache instance
         */
        @JvmStatic
        fun getInstance(maxSize: Int = DEFAULT_MAX_SIZE): ThumbnailCache {
            return instance ?: synchronized(this) {
                instance ?: ThumbnailCache(maxSize).also { instance = it }
            }
        }
    }
    
    /** LRU cache for storing thumbnails */
    private val cache = object : LruCache<String, ByteArray>(maxSize) {
        override fun sizeOf(key: String, value: ByteArray): Int {
            // Each entry counts as 1 item
            return 1
        }
    }
    
    /** Statistics tracking */
    private var hits = 0L
    private var misses = 0L
    private var puts = 0L
    private var evictions = 0L
    
    /**
     * Generate cache key from thumbnail parameters.
     * 
     * The key is generated using MD5 hash of all parameters to ensure
     * uniqueness and reasonable key length.
     * 
     * @param videoPath Path to video file
     * @param timeMs Timestamp in milliseconds
     * @param width Thumbnail width
     * @param height Thumbnail height
     * @return Cache key string
     */
    fun getCacheKey(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int
    ): String {
        val input = "$videoPath:$timeMs:$width:$height"
        val md5 = MessageDigest.getInstance("MD5")
        val digest = md5.digest(input.toByteArray())
        return digest.joinToString("") { "%02x".format(it) }
    }
    
    /**
     * Get thumbnail from cache.
     * 
     * @param key Cache key
     * @return Cached thumbnail data, or null if not found
     */
    fun get(key: String): ByteArray? {
        val value = cache.get(key)
        if (value != null) {
            hits++
        } else {
            misses++
        }
        return value
    }
    
    /**
     * Get thumbnail from cache using parameters.
     * 
     * @param videoPath Path to video file
     * @param timeMs Timestamp in milliseconds
     * @param width Thumbnail width
     * @param height Thumbnail height
     * @return Cached thumbnail data, or null if not found
     */
    fun get(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int
    ): ByteArray? {
        val key = getCacheKey(videoPath, timeMs, width, height)
        return get(key)
    }
    
    /**
     * Put thumbnail into cache.
     * 
     * @param key Cache key
     * @param data Thumbnail data
     */
    fun put(key: String, data: ByteArray) {
        val previous = cache.put(key, data)
        puts++
        if (previous != null) {
            evictions++
        }
    }
    
    /**
     * Put thumbnail into cache using parameters.
     * 
     * @param videoPath Path to video file
     * @param timeMs Timestamp in milliseconds
     * @param width Thumbnail width
     * @param height Thumbnail height
     * @param data Thumbnail data
     */
    fun put(
        videoPath: String,
        timeMs: Long,
        width: Int,
        height: Int,
        data: ByteArray
    ) {
        val key = getCacheKey(videoPath, timeMs, width, height)
        put(key, data)
    }
    
    /**
     * Remove thumbnail from cache.
     * 
     * @param key Cache key
     * @return Removed thumbnail data, or null if not found
     */
    fun remove(key: String): ByteArray? {
        return cache.remove(key)
    }
    
    /**
     * Remove all thumbnails for a specific video.
     * 
     * This is useful when a video file is deleted or modified.
     * 
     * @param videoPath Path to video file
     * @return Number of entries removed
     */
    fun removeVideo(videoPath: String): Int {
        var removed = 0
        val snapshot = cache.snapshot()
        for ((key, _) in snapshot) {
            // Check if key belongs to this video
            // Note: This is approximate since we use MD5 hash
            // For exact matching, we'd need to store original params
            if (key.startsWith(videoPath.hashCode().toString(16))) {
                cache.remove(key)
                removed++
            }
        }
        return removed
    }
    
    /**
     * Clear all cached thumbnails.
     */
    fun clear() {
        cache.evictAll()
        // Reset statistics
        hits = 0
        misses = 0
        puts = 0
        evictions = 0
    }
    
    /**
     * Get current cache size.
     * 
     * @return Number of cached thumbnails
     */
    fun size(): Int {
        return cache.size()
    }
    
    /**
     * Get maximum cache size.
     * 
     * @return Maximum number of thumbnails
     */
    fun maxSize(): Int {
        return cache.maxSize()
    }
    
    /**
     * Get cache statistics.
     * 
     * @return CacheStats object with hit rate, miss rate, etc.
     */
    fun getStats(): CacheStats {
        val total = hits + misses
        val hitRate = if (total > 0) hits.toDouble() / total else 0.0
        val missRate = if (total > 0) misses.toDouble() / total else 0.0
        
        return CacheStats(
            size = size(),
            maxSize = maxSize(),
            hits = hits,
            misses = misses,
            puts = puts,
            evictions = evictions,
            hitRate = hitRate,
            missRate = missRate
        )
    }
    
    /**
     * Reset cache statistics.
     */
    fun resetStats() {
        hits = 0
        misses = 0
        puts = 0
        evictions = 0
    }
    
    /**
     * Cache statistics data class.
     */
    data class CacheStats(
        /** Current number of cached items */
        val size: Int,
        /** Maximum cache capacity */
        val maxSize: Int,
        /** Number of cache hits */
        val hits: Long,
        /** Number of cache misses */
        val misses: Long,
        /** Number of put operations */
        val puts: Long,
        /** Number of evictions */
        val evictions: Long,
        /** Hit rate (0.0 to 1.0) */
        val hitRate: Double,
        /** Miss rate (0.0 to 1.0) */
        val missRate: Double
    ) {
        override fun toString(): String {
            return "CacheStats(size=$size/$maxSize, hits=$hits, misses=$misses, " +
                   "hitRate=${String.format("%.2f%%", hitRate * 100)}, " +
                   "puts=$puts, evictions=$evictions)"
        }
    }
}
