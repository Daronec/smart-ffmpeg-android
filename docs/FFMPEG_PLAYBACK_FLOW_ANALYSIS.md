# Детальный анализ логики работы FFmpeg движка

## Оглавление

1. [Обзор архитектуры](#обзор-архитектуры)
2. [Порядок выполнения от открытия до воспроизведения](#порядок-выполнения)
3. [Критические проблемы и ошибки](#критические-проблемы)
4. [Правильная реализация](#правильная-реализация)
5. [Рекомендации](#рекомендации)

---

## Обзор архитектуры

### Основные компоненты

```
PlayerContext (главный контекст)
├── AVFormatContext (демультиплексор)
├── VideoState (видео декодер + рендер)
│   ├── PacketQueue (очередь пакетов)
│   ├── FrameQueue (очередь кадров)
│   ├── AVCodecContext (декодер)
│   └── VideoRenderGL (OpenGL рендер)
├── AudioState (аудио декодер + рендер)
│   ├── PacketQueue (очередь пакетов)
│   ├── FrameQueue (очередь кадров)
│   ├── AVCodecContext (декодер)
│   └── AudioTrack (Android audio output)
└── AVSyncGate (синхронизация A/V)
```

### Потоки выполнения

1. **Demux Thread** - читает пакеты из файла
2. **Video Decode Thread** - декодирует видео кадры
3. **Audio Decode Thread** - декодирует аудио сэмплы
4. **Render Loop Thread** - рендерит видео кадры (OpenGL)
5. **Audio Render Thread** - пишет аудио в AudioTrack
6. **AVSYNC Watchdog Thread** - мониторит синхронизацию
7. **Seek Watchdog Thread** - мониторит deadlock при seek

---

## Порядок выполнения от открытия до воспроизведения

### Фаза 1: Инициализация (prepare)

```
nativePrepare(path)
  └─> open_media(ctx, path)
       ├─> avformat_open_input()          // Открыть файл
       ├─> avformat_find_stream_info()    // Найти потоки
       ├─> av_find_best_stream(VIDEO)     // Найти видео поток
       ├─> av_find_best_stream(AUDIO)     // Найти аудио поток
       │
       ├─> Инициализация AudioState (если есть аудио)
       │    ├─> audio_decoder_init()
       │    ├─> audio_swr_init()
       │    └─> audio_threads_start()
       │         ├─> audio_decode_thread (запущен)
       │         └─> audio_render_thread (запущен)
       │
       ├─> Инициализация VideoState
       │    ├─> video_decoder_init()
       │    └─> НЕ запускаем decode thread (ждём surface)
       │
       ├─> avsync_gate_init()             // Инициализация AVSYNC
       └─> emit prepared event            // Уведомление Flutter
```

**КРИТИЧНО**: Demux thread НЕ запускается на этом этапе!

### Фаза 2: Подключение Surface (attach)

```
nativeAttachSurfaceTexture(surface)
  └─> player_attach_window(ctx, window)
       ├─> video_render_gl_attach_window()
       │    ├─> eglCreateWindowSurface()
       │    └─> eglMakeCurrent()
       │
       ├─> eglMakeCurrent(NULL) // Detach из JNI thread
       │
       └─> render_loop_start()
            └─> pthread_create(render_loop_wrapper)
                 └─> video_render_gl_render_loop()
                      ├─> eglMakeCurrent() // В render thread
                      ├─> AVSYNC-GATE открывается
                      └─> Ждёт кадры из frameQueue
```

**КРИТИЧНО**:

- EGL context должен быть detached из JNI thread перед render loop
- Render loop запускается ОДИН РАЗ и работает до detach
- AVSYNC-GATE открывается ТОЛЬКО после eglMakeCurrent успешно

### Фаза 3: Запуск воспроизведения (play)

```
nativePlay()
  └─> play(ctx)
       ├─> ctx->paused = 0
       ├─> clock_pause(&audio->clock, 0)  // Размораживаем audio clock
       ├─> clock_pause(&video->clock, 0)  // Размораживаем video clock
       │
       ├─> Запуск demux thread (если ещё не запущен)
       │    └─> pthread_create(demux_thread)
       │         └─> demux_thread()
       │              ├─> Ждёт AVSYNC-GATE открытия
       │              └─> av_read_frame() в цикле
       │                   ├─> Распределяет пакеты по очередям
       │                   ├─> video packets → video->packetQueue
       │                   └─> audio packets → audio->packetQueue
       │
       ├─> Запуск video decode thread (если ещё не запущен)
       │    └─> video_decode_thread_start()
       │         └─> video_decode_thread()
       │              ├─> packet_queue_get() // Берёт пакет
       │              ├─> avcodec_send_packet()
       │              ├─> avcodec_receive_frame()
       │              └─> frame_queue_put() // Кладёт кадр
       │
       └─> avsync_watchdog_start() // Запуск watchdog
```

**КРИТИЧНО**:

- Demux thread ждёт AVSYNC-GATE открытия (после eglMakeCurrent)
- Audio decode/render threads уже запущены с Фазы 1
- Video decode thread запускается ПОСЛЕ surface attach
- Watchdog запускается ТОЛЬКО после play(), не раньше

### Фаза 4: Воспроизведение (playback loop)

```
Render Loop (video_render_gl_render_loop)
  └─> while (!abort)
       ├─> frame_queue_peek() // Берём следующий кадр
       │
       ├─> AVSYNC проверка
       │    ├─> Если master = AUDIO
       │    │    ├─> audio_clock = AudioTrack.getPlaybackHeadPosition()
       │    │    ├─> video_pts = frame->pts
       │    │    ├─> drift = video_pts - audio_clock
       │    │    └─> Если drift > threshold → drop frame или wait
       │    │
       │    └─> Если master = VIDEO (video-only)
       │         ├─> video_clock = frame->pts
       │         └─> Рендерим без ожидания
       │
       ├─> video_render_gl_draw() // Рендер кадра
       │    ├─> glBindTexture()
       │    ├─> glDrawArrays()
       │    └─> Обновляем текстуры
       │
       ├─> eglSwapBuffers() // Показываем кадр
       │
       ├─> clock_set(&video->clock, frame->pts) // Обновляем video clock
       ├─> ctx->master_clock_ms = frame->pts * 1000 // Обновляем position
       │
       └─> frame_queue_next() // Освобождаем кадр

Audio Render Loop (audio_render_thread)
  └─> while (!abort)
       ├─> frame_queue_peek() // Берём аудио фрейм
       ├─> swr_convert() // Ресемплинг
       ├─> AudioTrack.write() // Пишем в AudioTrack
       ├─> clock_set(&audio->clock, frame->pts) // Обновляем audio clock
       └─> frame_queue_next() // Освобождаем фрейм

Demux Loop (demux_thread)
  └─> while (!abort)
       ├─> av_read_frame() // Читаем пакет
       ├─> Если video packet → packet_queue_put(video->packetQueue)
       ├─> Если audio packet → packet_queue_put(audio->packetQueue)
       └─> Если EOF → packet_queue_abort() и break

Video Decode Loop (video_decode_thread)
  └─> while (!abort)
       ├─> packet_queue_get() // Берём пакет
       ├─> avcodec_send_packet()
       ├─> avcodec_receive_frame()
       └─> frame_queue_put() // Кладём кадр

Audio Decode Loop (audio_decode_thread)
  └─> while (!abort)
       ├─> packet_queue_get() // Берём пакет
       ├─> avcodec_send_packet()
       ├─> avcodec_receive_frame()
       └─> frame_queue_put() // Кладём кадр
```

**КРИТИЧНО**:

- Render loop управляет timing через AVSYNC
- Audio clock = master для файлов с аудио
- Video clock = master для video-only файлов
- Position обновляется ТОЛЬКО после eglSwapBuffers

---

## Критические проблемы и ошибки

### 1. Race Condition: Demux vs Surface Ready

**Проблема**: Если demux thread запускается ДО готовности surface, первые кадры могут быть потеряны.

**Симптомы**:

- Чёрный экран при старте
- Первый кадр не показывается
- EOF достигается раньше времени (для коротких видео)

**Причина**:

```c
// ❌ НЕПРАВИЛЬНО
open_media() {
    // ...
    pthread_create(&ctx->demuxThread, NULL, demux_thread, ctx); // Запускаем сразу
}

// Demux начинает читать пакеты ДО готовности renderer
// Кадры попадают в frameQueue, но renderer ещё не готов их брать
// frameQueue переполняется → старые кадры дропаются
```

**Решение**:

```c
// ✅ ПРАВИЛЬНО
demux_thread() {
    // Ждём AVSYNC-GATE открытия (после eglMakeCurrent)
    while (!ctx->avsync_gate_open && !ctx->abort) {
        usleep(1000); // Ждём 1ms
    }

    // Теперь безопасно читать пакеты
    while (!ctx->abort) {
        av_read_frame(ctx->fmt, &pkt);
        // ...
    }
}
```

### 2. EGL Context Threading Issues

**Проблема**: EGLContext может быть current ТОЛЬКО в одном потоке одновременно.

**Симптомы**:

- EGL_BAD_ACCESS при eglMakeCurrent
- Render loop не запускается
- Чёрный экран

**Причина**:

```c
// ❌ НЕПРАВИЛЬНО
// JNI thread
video_render_gl_init() {
    eglMakeCurrent(display, surface, surface, context); // Context current в JNI thread
}

// Render thread
render_loop() {
    eglMakeCurrent(display, surface, surface, context); // ❌ EGL_BAD_ACCESS!
}
```

**Решение**:

```c
// ✅ ПРАВИЛЬНО
// JNI thread
video_render_gl_init() {
    eglMakeCurrent(display, dummy, dummy, context); // Init с dummy surface
    // ... GL init ...
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); // Detach
}

player_attach_window() {
    video_render_gl_attach_window(); // Создаём window surface
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); // Detach из JNI
    render_loop_start(); // Теперь render thread может сделать makeCurrent
}

// Render thread
render_loop() {
    eglMakeCurrent(display, surface, surface, context); // ✅ OK
}
```

### 3. AVSYNC Master Clock Selection

**Проблема**: Неправильный выбор master clock приводит к рассинхрону A/V.

**Симптомы**:

- Аудио отстаёт от видео
- Видео отстаёт от аудио
- Прерывистое воспроизведение
- Кадры дропаются без причины

**Причина**:

```c
// ❌ НЕПРАВИЛЬНО: Используем AudioTrack.getPlaybackHeadPosition() как clock
audio_get_clock() {
    int64_t playback_head = AudioTrack_getPlaybackHeadPosition();
    return playback_head / sample_rate; // ❌ Неточно из-за буферизации
}

// ❌ НЕПРАВИЛЬНО: Переключаем master во время playback
if (audio_stalled) {
    master = VIDEO; // ❌ Вызывает скачок position
}
```

**Решение**:

```c
// ✅ ПРАВИЛЬНО: Используем PTS как audio clock
audio_get_clock() {
    return audio->clock.pts_sec; // PTS последнего записанного фрейма
}

// ✅ ПРАВИЛЬНО: Master lock после первого валидного выбора
avsync_init() {
    if (has_audio) {
        ctx->avsync.master = CLOCK_MASTER_AUDIO;
        ctx->avsync.master_locked = false; // Unlock до первого валидного выбора
    }
}

avsync_update() {
    if (!ctx->avsync.master_locked && audio_clock_valid && audio_playing) {
        ctx->avsync.master_locked = true; // ✅ Lock после первого валидного выбора
        // Больше НЕ переключаем master автоматически
    }
}

// Unlock ТОЛЬКО при:
// - seek
// - pause → play
// - source change
```

### 4. Seek Deadlock

**Проблема**: Seek может зависнуть, если decode/render threads ждут друг друга.

**Симптомы**:

- Seek не завершается
- UI зависает
- Приложение не отвечает

**Причина**:

```c
// ❌ НЕПРАВИЛЬНО: Seek блокирует decode
perform_seek() {
    pthread_mutex_lock(&seek_mutex);

    // Ждём завершения decode
    while (decode_in_progress) {
        pthread_cond_wait(&decode_cond, &seek_mutex); // ❌ Deadlock!
    }

    av_seek_frame();
    pthread_mutex_unlock(&seek_mutex);
}

// Decode ждёт seek
decode_thread() {
    pthread_mutex_lock(&seek_mutex); // ❌ Блокируется на seek_mutex
    // ...
}
```

**Решение**:

```c
// ✅ ПРАВИЛЬНО: Seek через флаги, без блокировки
player_seek() {
    // 1. Устанавливаем флаги
    ctx->seek.in_progress = true;
    ctx->seek.target_ms = target_ms;
    ctx->seek.seek_id = ++seek_serial; // Новая эпоха

    // 2. Abort decode/render (НЕ ждём завершения)
    ctx->video->abort = 1;
    ctx->audio->abort = 1;

    // 3. Seek выполняется в demux thread
    ctx->state.seek_req.seeking = true;
}

demux_thread() {
    while (!abort) {
        if (ctx->state.seek_req.seeking) {
            perform_fast_seek(); // Выполняем seek
            ctx->video->abort = 0; // Restart decode
            ctx->audio->abort = 0;
        }
        av_read_frame();
    }
}

// Decode проверяет serial для фильтрации старых кадров
decode_thread() {
    while (!abort) {
        packet_queue_get(&pkt);

        if (pkt.serial != ctx->seek_serial) {
            av_packet_unref(&pkt); // ✅ Дропаем старый пакет
            continue;
        }

        avcodec_send_packet();
        avcodec_receive_frame();
    }
}
```

### 5. Video-Only Files Issues

**Проблема**: Video-only файлы требуют специальной обработки, т.к. нет audio master clock.

**Симптомы**:

- Watchdog считает idle clock как stall
- Position не обновляется
- Первый кадр не показывается
- EOF достигается мгновенно

**Причина**:

```c
// ❌ НЕПРАВИЛЬНО: Watchdog не знает о video-only режиме
avsync_watchdog_thread() {
    while (!abort) {
        if (!clock_is_active(&ctx->audio->clock)) {
            // ❌ Считаем это stall, хотя это video-only файл
            emit_error("CLOCK_STALL");
        }
    }
}

// ❌ НЕПРАВИЛЬНО: Master = AUDIO для video-only
avsync_init() {
    ctx->avsync.master = CLOCK_MASTER_AUDIO; // ❌ Нет аудио!
}
```

**Решение**:

```c
// ✅ ПРАВИЛЬНО: Явный флаг video-only режима
open_media() {
    ctx->has_audio = (ctx->audioStream >= 0) ? 1 : 0;

    if (ctx->has_audio) {
        ctx->avsync.master = CLOCK_MASTER_AUDIO;
    } else {
        ctx->avsync.master = CLOCK_MASTER_VIDEO; // ✅ Video master
        avsync_gate_set_valid(&ctx->avsync_gate); // ✅ Сразу валиден
    }
}

// ✅ ПРАВИЛЬНО: Watchdog учитывает video-only
avsync_watchdog_thread() {
    while (!abort) {
        // Пропускаем проверку для video-only до первого frame
        bool is_video_only = (ctx->has_audio == 0);
        if (is_video_only && !ctx->video->first_frame_rendered) {
            continue; // ✅ Разрешаем idle clock до первого frame
        }

        // Проверяем stall только если условия выполнены
        if (avsync_gate_check_stall(&ctx->avsync_gate, 500000)) {
            emit_error("CLOCK_STALL");
        }
    }
}

// ✅ ПРАВИЛЬНО: Position из video clock для video-only
get_position() {
    if (ctx->video && !ctx->audio) {
        // Video-only - используем video clock
        return (int64_t)(ctx->video->clock.pts_sec * 1000);
    }

    // С аудио - используем master clock
    return ctx->master_clock_ms;
}
```

### 6. EOF Handling Issues

**Проблема**: EOF может быть обработан некорректно, вызывая ложные срабатывания watchdog.

**Симптомы**:

- Watchdog эмитит CLOCK_STALL при EOF
- Repeat mode не работает
- Auto-next не срабатывает

**Причина**:

```c
// ❌ НЕПРАВИЛЬНО: Watchdog не знает о EOF
avsync_watchdog_thread() {
    while (!abort) {
        if (clock_stalled) {
            emit_error("CLOCK_STALL"); // ❌ Но это EOF, не stall!
        }
    }
}

// ❌ НЕПРАВИЛЬНО: EOF не устанавливает флаг
demux_thread() {
    if (av_read_frame() == AVERROR_EOF) {
        // ❌ Не устанавливаем ctx->eof_reached
        break;
    }
}
```

**Решение**:

```c
// ✅ ПРАВИЛЬНО: Явный флаг EOF
handle_eof() {
    ctx->eof_reached = 1; // ✅ Устанавливаем флаг
    ctx->state.state = PLAYBACK_EOF;

    // Останавливаем watchdog
    avsync_watchdog_stop(ctx);

    // Обрабатываем repeat mode
    switch (ctx->state.repeat_mode) {
        case 0: // OFF
            emit_completed_event();
            break;
        case 1: // ONE
            player_seek(ctx, 0.0, false);
            ctx->eof_reached = 0; // ✅ Сбрасываем для repeat
            break;
        case 2: // ALL
            emit_next_event();
            break;
    }
}

// ✅ ПРАВИЛЬНО: Watchdog проверяет EOF
avsync_watchdog_thread() {
    while (!abort) {
        if (ctx->eof_reached) {
            continue; // ✅ EOF ≠ STALL
        }

        if (clock_stalled) {
            emit_error("CLOCK_STALL");
        }
    }
}

// ✅ ПРАВИЛЬНО: Защитный ASSERT
#ifdef DEBUG
if (ctx->eof_reached && clock_stalled) {
    ALOGE("ASSERT FAILED: EOF and STALL cannot happen together");
    abort(); // ✅ FATAL в debug
}
#endif
```

---

## Правильная реализация

### Правильный порядок инициализации

```c
// 1. Prepare (open_media)
nativePrepare(path) {
    open_media(ctx, path);
    // - Открыть файл
    // - Найти streams
    // - Инициализировать decoders
    // - Запустить audio threads (decode + render)
    // - НЕ запускать video decode
    // - НЕ запускать demux
    // - Эмитить prepared event
}

// 2. Attach Surface
nativeAttachSurfaceTexture(surface) {
    player_attach_window(ctx, window);
    // - Создать EGLSurface
    // - Detach EGL context из JNI thread
    // - Запустить render loop
    // - Открыть AVSYNC-GATE после eglMakeCurrent
}

// 3. Play
nativePlay() {
    play(ctx);
    // - Разморозить clocks
    // - Запустить demux thread (ждёт AVSYNC-GATE)
    // - Запустить video decode thread
    // - Запустить AVSYNC watchdog
}

// 4. Playback
// - Demux читает пакеты → packet queues
// - Decode декодирует пакеты → frame queues
// - Render берёт кадры → AVSYNC → eglSwapBuffers
// - Audio render пишет в AudioTrack
// - Position обновляется после eglSwapBuffers
```

### Правильная обработка Seek

```c
// Фаза 1: Запрос seek (UI thread)
player_seek(ctx, target_seconds, exact) {
    // 1. Проверка scrub spam
    if (ctx->seek.in_progress) {
        ctx->pending_seek_seconds = target_seconds;
        ctx->has_pending_seek = true;
        return 0; // ✅ Сохраняем pending seek
    }

    // 2. Инкремент serial (новая эпоха)
    int new_serial = atomic_fetch_add(&ctx->seek_serial, 1) + 1;

    // 3. Установка флагов
    ctx->seek.in_progress = true;
    ctx->seek.target_ms = target_seconds * 1000;
    ctx->seek.seek_id = new_serial;

    // 4. Сохранение последней позиции
    ctx->last_position_before_seek_ms = get_position(ctx);

    // 5. Инвалидация AVSYNC
    avsync_gate_invalidate(&ctx->avsync_gate, "seek started");
    avsync_gate_set_seek_in_progress(&ctx->avsync_gate, true);

    // 6. Pause audio
    audio_pause(ctx->audio);

    // 7. Reset clocks
    clock_set(&ctx->audio->clock, target_seconds);
    clock_set(&ctx->video->clock, target_seconds);

    // 8. Установка seek request для demux thread
    ctx->state.seek_req.seeking = true;
    ctx->state.seek_req.target_pts = target_pts;

    // 9. Запуск seek watchdog
    seek_watchdog_start(ctx);
}

// Фаза 2: Fast seek (demux thread)
demux_thread() {
    while (!abort) {
        if (ctx->state.seek_req.seeking) {
            perform_fast_seek(ctx);
        }
        av_read_frame();
    }
}

perform_fast_seek(ctx) {
    // 1. Abort decode threads
    ctx->video->abort = 1;
    ctx->audio->abort = 1;

    // 2. Flush queues
    packet_queue_flush(ctx->video->packetQueue);
    packet_queue_flush(ctx->audio->packetQueue);
    frame_queue_flush(ctx->video->frameQueue);
    frame_queue_flush(ctx->audio->frameQueue);

    // 3. Flush codec buffers
    avcodec_flush_buffers(ctx->video->codecCtx);
    avcodec_flush_buffers(ctx->audio->codecCtx);

    // 4. Seek в файле
    avformat_seek_file(ctx->fmt, video_stream, seek_ts, AVSEEK_FLAG_BACKWARD);

    // 5. Restart decode
    ctx->video->abort = 0;
    ctx->audio->abort = 0;
}

// Фаза 3: Exact seek (decode threads)
video_decode_thread() {
    while (!abort) {
        packet_queue_get(&pkt);

        // Проверка serial
        if (pkt.serial != ctx->seek_serial) {
            av_packet_unref(&pkt);
            continue; // ✅ Дропаем старый пакет
        }

        avcodec_send_packet(codec, &pkt);
        avcodec_receive_frame(codec, &frame);

        // Exact seek: дропаем кадры до target
        if (ctx->seek.in_progress && frame->pts < ctx->seek.target_pts) {
            av_frame_unref(&frame);
            continue; // ✅ Дропаем кадр до target
        }

        frame_queue_put(frameQueue, frame);
    }
}

// Фаза 4: First frame after seek (render loop)
render_loop() {
    while (!abort) {
        frame_queue_peek(&frame);

        if (ctx->waiting_first_frame_after_seek) {
            // Проверка PTS >= target
            if (frame->pts >= ctx->seek_target_pts) {
                // ✅ Первый кадр после seek
                ctx->waiting_first_frame_after_seek = 0;
                ctx->seek.in_progress = false;

                // Открываем AVSYNC-GATE
                avsync_gate_set_seek_in_progress(&ctx->avsync_gate, false);
                avsync_gate_set_valid(&ctx->avsync_gate);

                // Resume audio
                audio_resume(ctx->audio);

                // Останавливаем seek watchdog
                seek_watchdog_stop(ctx);

                // Проверяем pending seek
                if (ctx->has_pending_seek) {
                    player_seek(ctx, ctx->pending_seek_seconds, ctx->pending_seek_exact);
                    ctx->has_pending_seek = false;
                }
            }
        }

        video_render_gl_draw(renderer, frame);
        eglSwapBuffers();
        frame_queue_next();
    }
}
```

### Правильная обработка Pause/Resume

```c
// Pause
player_pause(ctx) {
    pthread_mutex_lock(&ctx->state.seek_mutex);

    if (ctx->paused) {
        pthread_mutex_unlock(&ctx->state.seek_mutex);
        return; // ✅ Уже на паузе
    }

    ctx->paused = 1;

    // 1. Останавливаем audio clock (master)
    if (ctx->audio) {
        clock_pause(&ctx->audio->clock, 1);
        ctx->audio->paused = 1;
    }

    // 2. Останавливаем video clock (для video-only)
    if (ctx->video && !ctx->audio) {
        clock_pause(&ctx->video->clock, 1);
    }

    pthread_mutex_unlock(&ctx->state.seek_mutex);

    // 3. Render loop продолжает работать, но с alpha fade
    // (управляется через video_render_gl_set_paused)
}

// Resume
play(ctx) {
    pthread_mutex_lock(&ctx->state.seek_mutex);

    // Проверяем, запущен ли clock
    bool clock_running = false;
    if (ctx->audio && clock_is_active(&ctx->audio->clock)) {
        clock_running = true;
    } else if (ctx->video && clock_is_active(&ctx->video->clock)) {
        clock_running = true;
    }

    if (clock_running && !ctx->paused) {
        pthread_mutex_unlock(&ctx->state.seek_mutex);
        return 0; // ✅ Уже играет
    }

    ctx->paused = 0;

    // 1. Размораживаем audio clock
    if (ctx->audio) {
        clock_pause(&ctx->audio->clock, 0);
        ctx->audio->paused = 0;
    }

    // 2. Размораживаем video clock (для video-only)
    if (ctx->video && !ctx->audio) {
        clock_pause(&ctx->video->clock, 0);
    }

    // 3. Unlock master (разрешаем переключение после pause→play)
    ctx->avsync.master_locked = false;

    pthread_mutex_unlock(&ctx->state.seek_mutex);

    // 4. Запускаем watchdog (если ещё не запущен)
    avsync_watchdog_start(ctx);
}
```

### Правильная обработка Dispose

```c
// Dispose (shutdown)
nativeDisposePlayerContext() {
    player_shutdown(ctx);
    // - Останавливаем все threads
    // - Освобождаем все ресурсы
    // - Закрываем файл
}

player_shutdown(ctx) {
    // Идемпотентность
    if (ctx->shutting_down) {
        return; // ✅ Уже завершаемся
    }

    ctx->shutting_down = 1;
    ctx->abort = 1;
    ctx->state.abort_request = 1;

    // 1. Останавливаем render loop
    render_loop_stop(ctx);

    // 2. Abort все queues (разбудит wait)
    frame_queue_abort(ctx->video->frameQueue);
    frame_queue_abort(ctx->audio->frameQueue);
    packet_queue_abort(ctx->video->packetQueue);
    packet_queue_abort(ctx->audio->packetQueue);

    // 3. Останавливаем decode threads
    video_threads_stop(ctx->video);
    audio_threads_stop(ctx->audio);

    // 4. Join demux thread
    if (ctx->demuxThread) {
        pthread_join(ctx->demuxThread, NULL);
        ctx->demuxThread = 0;
    }

    // 5. Останавливаем watchdog threads
    if (ctx->avsyncWatchdogThread) {
        pthread_join(ctx->avsyncWatchdogThread, NULL);
        ctx->avsyncWatchdogThread = 0;
    }

    if (ctx->seekWatchdogThread) {
        pthread_join(ctx->seekWatchdogThread, NULL);
        ctx->seekWatchdogThread = 0;
    }

    // 6. Замораживаем clocks
    if (ctx->audio) {
        clock_pause(&ctx->audio->clock, 1);
    }
    if (ctx->video) {
        clock_pause(&ctx->video->clock, 1);
    }

    // 7. Flush queues
    frame_queue_flush(ctx->video->frameQueue);
    frame_queue_flush(ctx->audio->frameQueue);
    packet_queue_flush(ctx->video->packetQueue);
    packet_queue_flush(ctx->audio->packetQueue);

    // 8. Освобождаем decoders
    video_decoder_destroy(ctx->video);
    audio_decoder_destroy(ctx->audio);

    // 9. Закрываем файл
    if (ctx->fmt) {
        avformat_close_input(&ctx->fmt);
    }

    // 10. Освобождаем mutexes
    pthread_mutex_destroy(&ctx->state.seek_mutex);
}
```

---

## Рекомендации

### 1. Архитектурные принципы

#### Разделение ответственности (SRP)

```
PlayerContext - координация всех компонентов
├── Demux (demux_thread) - чтение пакетов из файла
├── Video Pipeline
│   ├── VideoDecoder - декодирование видео
│   └── VideoRenderer - рендеринг OpenGL
├── Audio Pipeline
│   ├── AudioDecoder - декодирование аудио
│   └── AudioRenderer - вывод через AudioTrack
└── AVSync - синхронизация A/V
```

Каждый компонент имеет одну ответственность и не знает о деталях других.

#### Инверсия зависимостей (DIP)

```c
// ❌ НЕПРАВИЛЬНО: Прямая зависимость
render_loop() {
    AudioTrack_getPlaybackHeadPosition(); // Зависимость от Android API
}

// ✅ ПРАВИЛЬНО: Через абстракцию
render_loop() {
    audio_get_clock(ctx->audio); // Абстракция clock
}

audio_get_clock(AudioState *as) {
    return as->clock.pts_sec; // Реализация скрыта
}
```

### 2. Управление состоянием

#### Единый источник истины

```c
// ✅ ПРАВИЛЬНО: Одно место для каждого состояния
struct PlayerContext {
    // Seek state - ТОЛЬКО здесь
    SeekState seek;
    atomic_int seek_serial;

    // AVSYNC state - ТОЛЬКО здесь
    AvSyncState avsync;
    AVSyncGate avsync_gate;

    // Position - ТОЛЬКО здесь
    int64_t master_clock_ms;
};

// ❌ НЕПРАВИЛЬНО: Дублирование состояния
struct VideoState {
    int seek_in_progress; // ❌ Дублирует PlayerContext.seek.in_progress
};
```

#### Атомарные операции для многопоточности

```c
// ✅ ПРАВИЛЬНО: Атомарный счётчик для serial
atomic_int seek_serial;

int new_serial = atomic_fetch_add(&ctx->seek_serial, 1) + 1;

// ❌ НЕПРАВИЛЬНО: Неатомарная операция
ctx->seek_serial++; // Race condition!
```

### 3. Синхронизация потоков

#### Используйте флаги вместо блокировок

```c
// ✅ ПРАВИЛЬНО: Флаги для координации
ctx->seek.in_progress = true;
ctx->video->abort = 1; // Сигнал decode thread

// Decode thread проверяет флаг
if (ctx->video->abort) {
    break; // Выходим без блокировки
}

// ❌ НЕПРАВИЛЬНО: Блокировка
pthread_mutex_lock(&mutex);
while (condition) {
    pthread_cond_wait(&cond, &mutex); // Может deadlock
}
pthread_mutex_unlock(&mutex);
```

#### Минимизируйте критические секции

```c
// ✅ ПРАВИЛЬНО: Короткая критическая секция
pthread_mutex_lock(&mutex);
int value = ctx->some_value;
pthread_mutex_unlock(&mutex);

// Работаем с value без блокировки
process(value);

// ❌ НЕПРАВИЛЬНО: Длинная критическая секция
pthread_mutex_lock(&mutex);
int value = ctx->some_value;
process(value); // ❌ Блокируем другие threads
pthread_mutex_unlock(&mutex);
```

### 4. Обработка ошибок

#### Защитные ASSERT-ы в debug режиме

```c
// ✅ ПРАВИЛЬНО: ASSERT для критических инвариантов
#ifdef DEBUG
if (ctx->seek.in_progress && ctx->video->renderThread_started) {
    ALOGE("ASSERT FAILED: render during seek (FATAL)");
    abort(); // Останавливаем в debug
}
#endif

// В production просто логируем
if (ctx->seek.in_progress && ctx->video->renderThread_started) {
    ALOGW("Warning: render during seek detected");
}
```

#### Идемпотентность операций

```c
// ✅ ПРАВИЛЬНО: Идемпотентная функция
void player_shutdown(PlayerContext *ctx) {
    if (ctx->shutting_down) {
        return; // Уже завершаемся
    }
    ctx->shutting_down = 1;
    // ...
}

// Можно вызывать несколько раз безопасно
player_shutdown(ctx);
player_shutdown(ctx); // ✅ Ничего не делает
```

#### Graceful degradation

```c
// ✅ ПРАВИЛЬНО: Продолжаем работу при ошибках
if (audio_init_failed) {
    ALOGW("Audio init failed, continuing in video-only mode");
    ctx->has_audio = 0;
    ctx->avsync.master = CLOCK_MASTER_VIDEO;
    // Продолжаем работу
}

// ❌ НЕПРАВИЛЬНО: Полный отказ
if (audio_init_failed) {
    return -1; // ❌ Не можем воспроизвести видео
}
```

### 5. Производительность

#### Минимизация аллокаций

```c
// ✅ ПРАВИЛЬНО: Переиспользование буферов
struct FrameQueue {
    AVFrame *frames[MAX_QUEUE_SIZE]; // Пул кадров
    int read_index;
    int write_index;
};

// Берём кадр из пула
AVFrame *frame = fq->frames[fq->write_index];
av_frame_unref(frame); // Очищаем
// Используем frame

// ❌ НЕПРАВИЛЬНО: Аллокация в цикле
while (decoding) {
    AVFrame *frame = av_frame_alloc(); // ❌ Каждый раз новый
    // ...
    av_frame_free(&frame);
}
```

#### Избегание лишних копирований

```c
// ✅ ПРАВИЛЬНО: Передача по указателю
void process_frame(AVFrame *frame) {
    // Работаем с оригиналом
}

// ❌ НЕПРАВИЛЬНО: Копирование структуры
void process_frame(AVFrame frame) { // ❌ Копия всей структуры
    // ...
}
```

#### Оптимизация циклов

```c
// ✅ ПРАВИЛЬНО: Инварианты вне цикла
int stream_index = ctx->videoStream;
AVRational time_base = ctx->fmt->streams[stream_index]->time_base;

while (decoding) {
    // Используем закешированные значения
    double pts = pkt.pts * av_q2d(time_base);
}

// ❌ НЕПРАВИЛЬНО: Вычисления в цикле
while (decoding) {
    double pts = pkt.pts * av_q2d(ctx->fmt->streams[ctx->videoStream]->time_base);
    // ❌ Каждый раз обращаемся к структурам
}
```

### 6. Тестирование и отладка

#### Диагностические логи

```c
// ✅ ПРАВИЛЬНО: Структурированные логи с контекстом
ALOGI("🎬 demux_thread started (AVSYNC-GATE open, surface ready)");
ALOGI("🔍 demux_thread: videoStream=%d audioStream=%d", ctx->videoStream, ctx->audioStream);
ALOGD("📦 demux_thread: VIDEO packet pts=%lld stream_index=%d", pkt.pts, pkt.stream_index);

// Используем эмодзи для быстрой фильтрации:
// 🎬 - lifecycle events
// 🔍 - diagnostic info
// 📦 - packet/frame flow
// ✅ - success
// ❌ - error
// ⚠️ - warning
```

#### Watchdog для deadlock detection

```c
// ✅ ПРАВИЛЬНО: Watchdog с таймаутом
void *seek_watchdog_thread(void *arg) {
    usleep(1000000); // 1 секунда

    if (ctx->waiting_first_frame_after_seek) {
        ALOGE("❌ SEEK DEADLOCK: no frame after 1000ms");
        emit_error("SEEK_FRAME_ASSERT_FAILED");
        player_pause(ctx);
    }
}

// Запускаем при seek
seek_watchdog_start(ctx);

// Останавливаем при firstFrameAfterSeek
seek_watchdog_stop(ctx);
```

#### Метрики производительности

```c
// ✅ ПРАВИЛЬНО: Измерение времени операций
int64_t start_ts = av_gettime();

perform_seek(ctx);

int64_t elapsed_us = av_gettime() - start_ts;
ALOGI("⏱ Seek completed in %lld us", elapsed_us);

// Логируем медленные операции
if (elapsed_us > 100000) { // > 100ms
    ALOGW("⚠️ Slow seek detected: %lld us", elapsed_us);
}
```

### 7. Документация кода

#### Комментарии для сложной логики

```c
/// 🔥 КРИТИЧЕСКИЙ FIX: SEEK + AVSYNC PATCH - ШАГ 10.2
/// Правильный порядок операций при seek:
/// 1. serial++ (ПЕРВЫМ!) - это смена эпохи
/// 2. abort demux (через abort_request)
/// 3. abort decode (через ctx->audio->abort и ctx->video->abort)
/// 4. flush queues
/// 5. reset clocks
/// 6. av_seek_frame
/// 7. restart demux
/// 8. wait for first frame >= target
int perform_fast_seek(PlayerContext *ctx) {
    // 1. Инкремент serial
    int new_serial = atomic_fetch_add(&ctx->seek_serial, 1) + 1;

    // 2-8. Остальные шаги...
}
```

#### Документация инвариантов

```c
/// Инварианты после player_shutdown(ctx):
/// - ❌ render loop НЕ крутится
/// - ❌ decode threads НЕ работают
/// - ❌ audio callback НЕ вызывается
/// - ❌ frame / packet queue НЕ ждут
/// - ❌ getPosition НЕ увеличивается
/// - ❌ логов НЕТ
void player_shutdown(PlayerContext *ctx);
```

#### Документация контрактов

```c
/// 🔥 КРИТИЧЕСКИЙ FIX: AudioState Contract (RFC v1)
///
/// Переходы состояний:
/// 1️⃣ AUDIO_NO_AUDIO - нет audio stream в контейнере
/// 2️⃣ AUDIO_INITIALIZING - audio stream найден, инициализация начата
/// 3️⃣ AUDIO_INITIALIZED - AudioTrack создан, готов к воспроизведению
/// 4️⃣ AUDIO_READY - buffer primed, первый frame записан
/// 5️⃣ AUDIO_PLAYING - AudioTrack.getPlayState() == PLAYSTATE_PLAYING
/// 6️⃣ AUDIO_DEAD - терминальное состояние (фатальная ошибка)
typedef enum {
    AUDIO_NO_AUDIO = 0,
    AUDIO_INITIALIZING = 1,
    AUDIO_INITIALIZED = 2,
    AUDIO_READY = 3,
    AUDIO_PLAYING = 4,
    AUDIO_PAUSED = 5,
    AUDIO_STOPPED_BY_SYSTEM = 6,
    AUDIO_DEAD = 7
} AudioStateEnum;
```

---

## Заключение

### Ключевые принципы правильной реализации

1. **Правильный порядок инициализации**
   - Prepare → Attach Surface → Play
   - Demux ждёт AVSYNC-GATE открытия
   - Watchdog запускается ТОЛЬКО после play()

2. **Разделение ответственности**
   - Каждый компонент имеет одну задачу
   - Нет циклических зависимостей
   - Чистые интерфейсы между компонентами

3. **Единый источник истины**
   - Seek state - ТОЛЬКО в PlayerContext
   - AVSYNC state - ТОЛЬКО в AVSyncGate
   - Position - ТОЛЬКО из master_clock_ms

4. **Флаги вместо блокировок**
   - Минимум mutex-ов
   - Короткие критические секции
   - Атомарные операции для счётчиков

5. **Защитные механизмы**
   - ASSERT-ы для инвариантов в debug
   - Watchdog для deadlock detection
   - Graceful degradation при ошибках

6. **Производительность**
   - Переиспользование буферов
   - Минимум аллокаций
   - Оптимизация циклов

7. **Тестируемость**
   - Структурированные логи
   - Метрики производительности
   - Диагностические флаги

### Типичные ошибки, которых нужно избегать

❌ Запуск demux до готовности surface
❌ EGL context current в нескольких потоках
❌ Неправильный выбор master clock
❌ Блокировки в критических путях
❌ Отсутствие защиты от deadlock
❌ Игнорирование video-only режима
❌ Смешивание EOF и STALL
❌ Дублирование состояния
❌ Аллокации в циклах
❌ Отсутствие идемпотентности

### Контрольный чеклист для review

✅ Demux ждёт AVSYNC-GATE?
✅ EGL context detached из JNI thread?
✅ Master clock выбран правильно?
✅ Seek использует serial для фильтрации?
✅ Watchdog учитывает video-only и EOF?
✅ Position обновляется после eglSwapBuffers?
✅ Shutdown идемпотентен?
✅ ASSERT-ы для критических инвариантов?
✅ Логи структурированы и информативны?
✅ Нет race conditions в многопоточном коде?

---

**Документ создан**: 2026-02-17  
**Версия**: 1.0  
**Автор**: Kiro AI Assistant  
**Статус**: Финальная версия
