# Smart FFmpeg Android - API Documentation

## Overview

This directory contains API documentation for the Smart FFmpeg Android native code.

## Generating Documentation

### Prerequisites

Install Doxygen (see [INSTALL_DOXYGEN.md](./INSTALL_DOXYGEN.md) for detailed instructions):

**Quick install (requires admin rights):**

```powershell
# Open PowerShell as Administrator
choco install doxygen.install -y
```

**Alternative:** Download from https://www.doxygen.nl/download.html

### Generate HTML Documentation

```bash
cd docs
doxygen Doxyfile
```

The generated documentation will be in `docs/output/html/index.html`

## Documentation Structure

### Main Files

- **ffmpeg_bridge.cpp** - C++ JNI bridge (primary implementation)
  - `extractThumbnail()` - Extract video thumbnail
  - `getVideoDuration()` - Get video duration
  - `getVideoMetadata()` - Get video metadata
  - `getFFmpegVersion()` - Get FFmpeg version

- **ffmpeg_bridge_jni.c** - C JNI bridge (extended implementation)
  - Enhanced `extractThumbnail()` with better seeking
  - Extended `getVideoMetadata()` with FPS, rotation, audio info
  - `getVideoMetadataJson()` - JSON-formatted metadata

- **jni_bridge.c** - JNI bridge for video player
  - Player lifecycle management
  - Callbacks for playback events
  - Thread management

## API Usage Examples

### Extract Thumbnail

```kotlin
val thumbnail = SmartFfmpegBridge.extractThumbnail(
    videoPath = "/path/to/video.mp4",
    timeMs = 5000,  // 5 seconds
    width = 320,
    height = 180
)
```

### Get Video Duration

```kotlin
val durationMs = SmartFfmpegBridge.getVideoDuration("/path/to/video.mp4")
println("Duration: ${durationMs / 1000} seconds")
```

### Get Video Metadata

```kotlin
val metadata = SmartFfmpegBridge.getVideoMetadata("/path/to/video.mp4")
val width = metadata["width"] as Int
val height = metadata["height"] as Int
val duration = metadata["duration"] as Long
```

## Documentation Standards

All public functions should include:

- **@brief** - Short description
- **@param** - Parameter descriptions
- **@return** - Return value description
- **@note** - Important notes
- **@warning** - Warnings and caveats
- **@see** - Related functions
- **@par Example** - Usage examples

## Contributing

When adding new functions, please:

1. Add Doxygen comments following the existing style
2. Include usage examples
3. Document all parameters and return values
4. Add warnings for potential issues
5. Regenerate documentation and verify

## License

See LICENSE file in the root directory.
