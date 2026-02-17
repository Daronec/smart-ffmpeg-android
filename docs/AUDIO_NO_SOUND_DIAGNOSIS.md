# Диагностика проблемы отсутствия звука

## Проблема

Пользователь сообщил: "при запуске видео не было звука, видео шло, но звука не было"

## Анализ кода

### 1. Инициализация Audio Pipeline

Проверил полный flow инициализации audio:

#### 1.1 `open_media()` - Инициализация AudioState

```c
// native/smart-ffmpeg-android/src/main/cpp/native_media_engine/ffmpeg_player/ffmpeg_player.c:1049-1200

// ✅ Правильно: Ищем audio stream
ctx->audioStream = av_find_best_stream(ctx->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);

// ✅ Правильно: Валидация audio stream
if (ctx->audioStream >= 0) {
    // Проверяем индекс и codec_type
    AVStream *st = ctx->fmt->streams[ctx->audioStream];
    if (st && st->codecpar && st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
        ALOGI("🔊 Audio stream found: %d", ctx->audioStream);
    }
}

// ✅ Правильно: Создаём AudioState
ctx->audio = (AudioState *)calloc(1, sizeof(AudioState));

// ✅ Правильно: Инициализируем decoder
ret = audio_decoder_init(ctx->audio, audio_stream);

// ✅ Правильно: Инициализируем swr (resampler)
ret = audio_swr_init(ctx->audio);

// ✅ Правильно: Запускаем audio threads
ret = audio_threads_start(ctx->audio, ctx->jvm);
```

#### 1.2 `audio_threads_start()` - Запуск Audio Threads

```c
// native/smart-ffmpeg-android/src/main/cpp/native_media_engine/ffmpeg_player/audio_renderer.c:738-820

// ✅ Правильно: Инициализируем AudioTrack
if (!audio_render_init(&as->audio_render, jvm, as->sample_rate, as->channels)) {
    ALOGE("❌ Failed to initialize AudioTrack");
    return -1;
}

// ✅ Правильно: Запускаем AudioTrack
audio_render_start(&as->audio_render);

// ✅ Правильно: Запускаем decode thread
pthread_create(&as->decodeThread, NULL, audio_decode_thread, as);

// ✅ Правильно: Запускаем render thread
pthread_create(&as->renderThread, NULL, audio_render_thread, as);
```

### 2. Audio Decode Thread

```c
// native/smart-ffmpeg-android/src/main/cpp/native_media_engine/ffmpeg_player/audio_renderer.c:330-520

static void *audio_decode_thread(void *arg) {
    AudioState *as = (AudioState *)arg;

    while (!as->abort) {
        // ✅ Правильно: Извлекаем пакет из очереди
        int ret = packet_queue_get(as->packetQueue, &pkt, true);

        // ✅ Правильно: Декодируем пакет
        avcodec_send_packet(as->codecCtx, &pkt);
        avcodec_receive_frame(as->codecCtx, frame);

        // ✅ Правильно: Ресемплинг в S16 stereo
        swr_convert(as->swr, resampled_data, out_samples, frame->data, frame->nb_samples);

        // ✅ Правильно: Добавляем в frame queue
        frame_queue_push(as->frameQueue, out, pts, current_serial);
    }
}
```

### 3. Audio Render Thread

```c
// native/smart-ffmpeg-android/src/main/cpp/native_media_engine/ffmpeg_player/audio_renderer.c:40-330

static void *audio_render_thread(void *arg) {
    AudioState *as = (AudioState *)arg;

    while (!as->abort) {
        // ✅ Правильно: Проверяем pause
        if (as->paused) {
            usleep(5000);
            continue;
        }

        // ✅ Правильно: Извлекаем кадр из очереди
        frame_queue_pop(as->frameQueue, &af, true);

        // ✅ Правильно: Записываем в AudioTrack
        int written = audio_render_write(&as->audio_render, pcm, pcm_size);

        // ✅ Правильно: Обновляем audio clock
        if (written > 0) {
            as->clock.clock = frame_pts + frame_duration - as->clock.latency;
            as->clock.valid = 1;
        }
    }
}
```

### 4. Demux Thread

```c
// native/smart-ffmpeg-android/src/main/cpp/native_media_engine/ffmpeg_player/ffmpeg_player.c:41-100

void *demux_thread(void *arg) {
    PlayerContext *ctx = (PlayerContext *)arg;

    // ⚠️ КРИТИЧНО: Ждём AVSYNC-GATE открытия
    while (!ctx->avsync_gate_open && !ctx->state.abort_request) {
        usleep(1000);
    }

    while (!ctx->state.abort_request) {
        // ✅ Правильно: Читаем пакет
        int ret = av_read_frame(ctx->fmt, &pkt);

        // ✅ Правильно: Распределяем по очередям
        if (pkt.stream_index == ctx->audioStream) {
            packet_queue_put(ctx->audio->packetQueue, &pkt);
        }
    }
}
```

## Возможные причины отсутствия звука

### Причина 1: Demux thread не запущен

**Вероятность: ВЫСОКАЯ**

Demux thread запускается в трёх местах:

1. `video_render_gl.c:2795` - после AVSYNC-GATE открытия
2. `native_player_jni.c:1627` - fallback в nativePlay
3. `native_player_jni.c:2251` - в nativeAttachSurfaceTexture

**Проблема**: Если demux thread не запустился, audio пакеты не попадают в `audio->packetQueue`

**Диагностика**:

```c
// Проверить логи:
ALOGI("🎬 demux_thread started (AVSYNC-GATE open, surface ready)");
ALOGD("📦 demux_thread: audio packet pts=%lld", pkt.pts);
```

**Решение**: Убедиться, что demux thread запущен после `surfaceReady`

### Причина 2: Audio threads не запущены

**Вероятность: СРЕДНЯЯ**

Audio threads запускаются в `audio_threads_start()` при `open_media()`

**Проблема**: Если threads не запустились, audio не декодируется и не рендерится

**Диагностика**:

```c
// Проверить логи:
ALOGI("✅ Audio decode thread started");
ALOGI("✅ Audio render thread started");
```

**Решение**: Проверить, что `audio_threads_start()` вернул 0 (успех)

### Причина 3: AudioTrack не запущен

**Вероятность: СРЕДНЯЯ**

AudioTrack запускается в `audio_render_start()` при `audio_threads_start()`

**Проблема**: Если AudioTrack не в состоянии PLAYSTATE_PLAYING, звук не воспроизводится

**Диагностика**:

```c
// Проверить логи:
ALOGI("✅ AudioTrack started");
ALOGI("🎧 AudioState: AUDIO_INITIALIZED → AUDIO_PLAYING");
```

**Решение**: Проверить, что `audio_render_start()` успешно вызвал `AudioTrack.play()`

### Причина 4: Audio paused

**Вероятность: НИЗКАЯ**

Audio может быть на паузе из-за `as->paused = 1`

**Проблема**: Render thread пропускает запись при `as->paused`

**Диагностика**:

```c
// В audio_render_thread:
if (as->paused) {
    usleep(5000);
    continue;  // ❌ Не пишем audio
}
```

**Решение**: Убедиться, что `as->paused = 0` после `play()`

### Причина 5: AVSYNC-GATE закрыт

**Вероятность: НИЗКАЯ**

Demux thread ждёт открытия AVSYNC-GATE

**Проблема**: Если gate не открыт, demux не читает пакеты

**Диагностика**:

```c
// В demux_thread:
while (!ctx->avsync_gate_open && !ctx->state.abort_request) {
    usleep(1000);  // ❌ Ждём gate
}
```

**Решение**: Убедиться, что `ctx->avsync_gate_open = 1` после `surfaceReady`

### Причина 6: Audio stream не найден

**Вероятность: ОЧЕНЬ НИЗКАЯ**

Audio stream может отсутствовать в файле

**Проблема**: `ctx->audioStream = -1` → audio не инициализируется

**Диагностика**:

```c
// Проверить логи:
ALOGI("🔊 Audio stream found: %d", ctx->audioStream);
ALOGI("✅ Video-only mode enabled: has_audio=%d", ctx->has_audio);
```

**Решение**: Проверить, что файл содержит audio stream

## Рекомендации по диагностике

### Шаг 1: Проверить логи инициализации

Искать в logcat:

```
🔊 Audio stream found
✅ AudioState initialized
✅ Audio decode thread started
✅ Audio render thread started
✅ AudioTrack started
```

### Шаг 2: Проверить логи demux thread

Искать в logcat:

```
🎬 demux_thread started
📦 demux_thread: audio packet pts=...
```

### Шаг 3: Проверить логи audio render

Искать в logcat:

```
🔊 AudioClock: clock=... (pts=..., duration=..., latency=...)
🎧 AudioState: AUDIO_INITIALIZED → AUDIO_PLAYING
```

### Шаг 4: Проверить audio state transitions

Искать в logcat:

```
🎧 AudioState: AUDIO_INITIALIZING
🎧 AudioState: AUDIO_INITIALIZED
🎧 AudioState: AUDIO_READY
🎧 AudioState: AUDIO_PLAYING
```

### Шаг 5: Проверить AVSYNC master

Искать в logcat:

```
🎛 AVSYNC MASTER = AUDIO
✅ AVSYNC: Master switch VIDEO → AUDIO
```

## Наиболее вероятная причина

**ГИПОТЕЗА**: Demux thread не запущен или запущен слишком поздно

**Обоснование**:

1. Видео воспроизводится → video decode работает
2. Звука нет → audio decode не работает или не получает пакеты
3. Demux thread отвечает за распределение пакетов по очередям

**Проверка**:

1. Добавить логирование в `demux_thread`:

```c
ALOGI("📦 demux_thread: audio packet pts=%lld (stream_index=%d)", pkt.pts, pkt.stream_index);
```

2. Проверить, что `ctx->audio->packetQueue` не пустая:

```c
ALOGI("📦 audio packetQueue size: %d", packet_queue_size(ctx->audio->packetQueue));
```

3. Проверить, что audio decode thread получает пакеты:

```c
ALOGI("🔊 audio_decode_thread: received packet pts=%lld", pkt.pts);
```

## Следующие шаги

1. **Собрать полные логи** с момента `open_media()` до момента воспроизведения
2. **Проверить наличие** всех критических логов из списка выше
3. **Определить точку отказа** в audio pipeline:
   - Demux не читает audio пакеты?
   - Decode не получает пакеты из очереди?
   - Render не получает кадры из очереди?
   - AudioTrack не воспроизводит PCM данные?

4. **Добавить дополнительное логирование** в критические точки:
   - `demux_thread`: количество audio пакетов
   - `audio_decode_thread`: количество декодированных кадров
   - `audio_render_thread`: количество записанных байт в AudioTrack

## Код для добавления диагностики

### В demux_thread:

```c
static int audio_packet_count = 0;
if (pkt.stream_index == ctx->audioStream) {
    audio_packet_count++;
    if (audio_packet_count % 100 == 0) {
        ALOGI("📦 demux_thread: %d audio packets sent", audio_packet_count);
    }
    packet_queue_put(ctx->audio->packetQueue, &pkt);
}
```

### В audio_decode_thread:

```c
static int audio_frame_count = 0;
if (ret == 0) {  // avcodec_receive_frame успешно
    audio_frame_count++;
    if (audio_frame_count % 100 == 0) {
        ALOGI("🔊 audio_decode_thread: %d frames decoded", audio_frame_count);
    }
}
```

### В audio_render_thread:

```c
static int audio_write_count = 0;
if (written > 0) {
    audio_write_count++;
    if (audio_write_count % 100 == 0) {
        ALOGI("🔊 audio_render_thread: %d writes to AudioTrack", audio_write_count);
    }
}
```

## Заключение

Проблема отсутствия звука скорее всего связана с одной из следующих причин:

1. **Demux thread не запущен** (наиболее вероятно)
2. **Audio threads не запущены** (средняя вероятность)
3. **AudioTrack не в состоянии PLAYING** (средняя вероятность)

Для точной диагностики необходимо:

1. Собрать полные логи воспроизведения
2. Проверить наличие критических логов
3. Добавить дополнительное логирование в audio pipeline

Код инициализации audio выглядит правильно, проблема скорее всего в порядке запуска компонентов или в race condition между demux/decode/render threads.
