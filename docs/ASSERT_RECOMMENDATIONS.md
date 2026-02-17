# Рекомендации по дополнительным ASSERT-ам

**Дата**: 2026-02-17  
**Статус**: Анализ завершён

---

## Текущее состояние

Код FFmpeg Player уже имеет **отличное покрытие ASSERT-ами**:

### Существующие ASSERT-ы (найдено 20+ проверок):

1. **AVSYNC проверки** (`avsync.c`):
   - Clock regression (audio/video clock не должны идти назад)
   - Clock drift (audio/video не должны расходиться > 0.5s)
   - Master clock validity (master должен быть valid)
   - Audio stall detection (audio не должен stall если он master)

2. **Seek проверки** (`ffmpeg_player.c`, `video_render_gl.c`):
   - Clocks invalidated before seek
   - First frame PTS >= seek target
   - No render during seek
   - No position emit during seek

3. **Queue проверки** (`video_render_gl.c`):
   - Queue size <= VIDEO_QUEUE_MAX (3 кадра)
   - Queue overflow protection

4. **Watchdog проверки** (`ffmpeg_player_lifecycle.c`):
   - STALL и EOF не могут быть одновременно

5. **Clock проверки** (`video_renderer.c`, `audio_renderer.c`):
   - Clock не должен быть NaN
   - PTS не должен быть broken

6. **FSM проверки** (`ffmpeg_player_lifecycle.c`):
   - Playback mode должен соответствовать операции
   - Background/foreground state consistency

---

## Рекомендации по дополнительным ASSERT-ам

### Приоритет HIGH: Критические проверки

#### 1. Проверка валидности указателей перед использованием

**Где добавить**: Все публичные API функции

**Пример** (`ffmpeg_player.c`):

```c
int play(PlayerContext *ctx) {
    #ifdef DEBUG
    assert(ctx != NULL && "play() called with NULL context");
    assert(ctx->fmt != NULL && "play() called before open_media()");
    assert(ctx->video != NULL && "play() called without video stream");
    #endif

    // ... остальной код
}
```

**Файлы для добавления**:

- `ffmpeg_player.c`: `play()`, `player_pause()`, `player_seek()`
- `ffmpeg_player_lifecycle.c`: `player_attach_window()`, `player_detach_window()`
- `video_render_gl.c`: `video_render_gl_init()`, `video_render_gl_render_frame()`

#### 2. Проверка FSM state перед операциями

**Где добавить**: Функции изменения состояния

**Пример** (`ffmpeg_player.c`):

```c
int play(PlayerContext *ctx) {
    #ifdef DEBUG
    // play() можно вызывать только из STOPPED или PAUSED
    assert((ctx->state.state == PLAYBACK_STOPPED ||
            ctx->state.state == PLAYBACK_RUNNING) &&
           "play() called in invalid state");
    #endif

    // ... остальной код
}
```

**Файлы для добавления**:

- `ffmpeg_player.c`: `play()`, `player_pause()`, `handle_eof()`

#### 3. Проверка thread safety инвариантов

**Где добавить**: Критические секции с мьютексами

**Пример** (`frame_queue.c`):

```c
int frame_queue_push(FrameQueue *fq, AVFrame *frame, double pts, int serial) {
    #ifdef DEBUG
    assert(fq != NULL && "frame_queue_push() called with NULL queue");
    assert(frame != NULL && "frame_queue_push() called with NULL frame");
    assert(!isnan(pts) && "frame_queue_push() called with NaN pts");
    #endif

    pthread_mutex_lock(&fq->mutex);

    #ifdef DEBUG
    // Проверяем, что size не превышает max_size
    assert(fq->size <= fq->max_size && "Queue size exceeds max_size");
    #endif

    // ... остальной код
}
```

**Файлы для добавления**:

- `frame_queue.c`: `frame_queue_push()`, `frame_queue_pop()`
- `packet_queue.c`: `packet_queue_put()`, `packet_queue_get()`

---

### Приоритет MEDIUM: Дополнительные проверки

#### 4. Проверка инвариантов очередей

**Где добавить**: Операции с очередями

**Пример** (`frame_queue.c`):

```c
int frame_queue_size(FrameQueue *fq) {
    #ifdef DEBUG
    assert(fq != NULL && "frame_queue_size() called with NULL queue");
    assert(fq->size >= 0 && "Queue size is negative");
    assert(fq->size <= fq->max_size && "Queue size exceeds max_size");
    assert(fq->read_index >= 0 && fq->read_index < FRAME_QUEUE_SIZE &&
           "Invalid read_index");
    assert(fq->windex >= 0 && fq->windex < FRAME_QUEUE_SIZE &&
           "Invalid windex");
    #endif

    // ... остальной код
}
```

#### 5. Проверка EGL context state

**Где добавить**: EGL операции

**Пример** (`video_render_gl.c`):

```c
int video_render_gl_render_frame(...) {
    #ifdef DEBUG
    // Проверяем, что EGL context current в правильном потоке
    EGLContext current = eglGetCurrentContext();
    assert(current == vr->egl_context &&
           "EGL context not current in render thread");
    #endif

    // ... остальной код
}
```

#### 6. Проверка audio/video sync инвариантов

**Где добавить**: AVSYNC операции

**Пример** (`avsync.c`):

```c
void avsync_update(PlayerContext *ctx) {
    #ifdef DEBUG
    // Если есть audio, audio clock должен быть valid
    if (ctx->has_audio && ctx->audio) {
        assert(ctx->audio->clock.valid &&
               "Audio clock invalid when has_audio=true");
    }

    // Video clock всегда должен быть valid при playback
    if (ctx->state.state == PLAYBACK_RUNNING && ctx->video) {
        assert(ctx->video->clock.valid &&
               "Video clock invalid during playback");
    }
    #endif

    // ... остальной код
}
```

---

### Приоритет LOW: Оптимизационные проверки

#### 7. Проверка производительности критических путей

**Где добавить**: Горячие циклы

**Пример** (`video_render_gl.c`):

```c
static void *video_render_gl_render_loop(void *arg) {
    #ifdef DEBUG
    int64_t loop_start = av_gettime();
    int frame_count = 0;
    #endif

    while (!vr->abort_request) {
        // ... render frame ...

        #ifdef DEBUG
        frame_count++;
        if (frame_count % 300 == 0) { // Каждые 10 секунд при 30fps
            int64_t elapsed = av_gettime() - loop_start;
            double fps = (double)frame_count / (elapsed / 1000000.0);
            assert(fps >= 15.0 && "Render loop FPS too low (< 15fps)");
        }
        #endif
    }
}
```

---

## Итоговые рекомендации

### Что НЕ нужно добавлять:

1. ❌ Дублирующие ASSERT-ы (уже есть отличное покрытие)
2. ❌ ASSERT-ы в горячих циклах (влияет на производительность даже в debug)
3. ❌ ASSERT-ы для проверки внешних данных (используй runtime проверки)

### Что стоит добавить:

1. ✅ Проверки валидности указателей в публичных API (HIGH)
2. ✅ Проверки FSM state перед операциями (HIGH)
3. ✅ Проверки thread safety инвариантов (HIGH)
4. ✅ Проверки инвариантов очередей (MEDIUM)
5. ✅ Проверки EGL context state (MEDIUM)

### Оценка трудозатрат:

- **HIGH приоритет**: ~2-3 часа (добавить 15-20 ASSERT-ов)
- **MEDIUM приоритет**: ~1-2 часа (добавить 10-15 ASSERT-ов)
- **LOW приоритет**: ~1 час (добавить 5-10 ASSERT-ов)

**Итого**: ~4-6 часов для полного покрытия

---

## Заключение

Текущее покрытие ASSERT-ами уже **очень хорошее** (20+ критических проверок).

Дополнительные ASSERT-ы из этого документа улучшат:

- Раннюю детекцию ошибок в debug режиме
- Документирование инвариантов кода
- Упрощение отладки при разработке новых фич

**Рекомендация**: Начать с HIGH приоритета (проверки указателей и FSM state).
