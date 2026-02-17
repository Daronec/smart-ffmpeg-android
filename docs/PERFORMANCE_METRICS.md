# Метрики производительности FFmpeg Player

**Дата**: 2026-02-17  
**Статус**: Рекомендации готовы

---

## Текущее состояние

Код FFmpeg Player имеет **минимальное покрытие метриками**:

### Существующие метрики:

1. **Render heartbeat** (`video_render_gl.c`):
   - `last_render_ts_ms` - timestamp последнего успешного render
   - Используется для RENDER_STALL_ASSERT

2. **Frame hold duration** (`video_render_gl.c`):
   - `hold_start_time` - начало hold кадра
   - `hold_duration` - длительность hold
   - Используется для защиты от deadlock

3. **AVSYNC timestamps** (`avsync.c`):
   - `last_audio_clock_ts` - timestamp последнего обновления audio clock
   - `last_video_clock_ts` - timestamp последнего обновления video clock
   - Используется для stall detection

### Проблемы:

1. **Нет измерения времени критических операций** (seek, open_media, first_frame)
2. **Нет счётчиков событий** (dropped frames, seek count, stall count)
3. **Нет экспорта метрик** в Flutter для мониторинга
4. **Нет агрегации** - метрики не собираются в одном месте

---

## Рекомендуемые метрики

### 1. Критические операции (Timing Metrics)

#### Seek Performance

```c
typedef struct SeekMetrics {
    int64_t seek_start_ts;      // Начало seek (microseconds)
    int64_t seek_end_ts;        // Конец seek (microseconds)
    int64_t seek_duration_us;   // Длительность seek (microseconds)
    int seek_count;             // Количество seek операций
    int seek_timeout_count;     // Количество seek timeouts
} SeekMetrics;
```

**Измеряемые события**:

- Время от `player_seek()` до `firstFrameAfterSeek`
- Среднее время seek
- Максимальное время seek
- Количество seek timeouts (> 1200ms)

#### Open Media Performance

```c
typedef struct OpenMediaMetrics {
    int64_t open_start_ts;      // Начало open_media (microseconds)
    int64_t open_end_ts;        // Конец open_media (microseconds)
    int64_t open_duration_us;   // Длительность open_media (microseconds)
} OpenMediaMetrics;
```

**Измеряемые события**:

- Время от `open_media()` до `prepared` event
- Время от `prepared` до `firstFrame`

#### First Frame Performance

```c
typedef struct FirstFrameMetrics {
    int64_t prepare_start_ts;   // Начало prepare (microseconds)
    int64_t first_frame_ts;     // Первый кадр (microseconds)
    int64_t ttff_us;            // Time To First Frame (microseconds)
} FirstFrameMetrics;
```

**Измеряемые события**:

- TTFF (Time To First Frame) - от `open_media()` до первого кадра
- Это ключевая метрика для UX

### 2. Счётчики событий (Event Counters)

```c
typedef struct EventCounters {
    // Frame counters
    int64_t frames_rendered;    // Количество отрендеренных кадров
    int64_t frames_dropped;     // Количество dropped кадров
    int64_t frames_late;        // Количество late кадров

    // AVSYNC counters
    int avsync_stall_count;     // Количество AVSYNC stalls
    int avsync_resync_count;    // Количество AVSYNC resyncs
    int master_switch_count;    // Количество master clock switches

    // Seek counters
    int seek_count;             // Количество seek операций
    int seek_timeout_count;     // Количество seek timeouts

    // Error counters
    int decode_error_count;     // Количество decode ошибок
    int render_error_count;     // Количество render ошибок
} EventCounters;
```

### 3. Агрегированные метрики (Aggregated Metrics)

```c
typedef struct AggregatedMetrics {
    // FPS metrics
    double current_fps;         // Текущий FPS
    double average_fps;         // Средний FPS
    double min_fps;             // Минимальный FPS
    double max_fps;             // Максимальный FPS

    // Frame timing
    double average_frame_time_ms;   // Среднее время между кадрами
    double max_frame_time_ms;       // Максимальное время между кадрами

    // AVSYNC metrics
    double average_avsync_drift_ms; // Средний AVSYNC drift
    double max_avsync_drift_ms;     // Максимальный AVSYNC drift

    // Seek metrics
    double average_seek_time_ms;    // Среднее время seek
    double max_seek_time_ms;        // Максимальное время seek
} AggregatedMetrics;
```

---

## Структура метрик

### Глобальная структура

```c
typedef struct PerformanceMetrics {
    // Timing metrics
    SeekMetrics seek;
    OpenMediaMetrics open_media;
    FirstFrameMetrics first_frame;

    // Event counters
    EventCounters counters;

    // Aggregated metrics
    AggregatedMetrics aggregated;

    // Timestamps
    int64_t session_start_ts;   // Начало сессии
    int64_t last_update_ts;     // Последнее обновление метрик

    // Mutex для thread-safety
    pthread_mutex_t mutex;
} PerformanceMetrics;
```

### Добавление в PlayerContext

```c
typedef struct PlayerContext {
    // ... существующие поля ...

    // Performance metrics
    PerformanceMetrics metrics;
} PlayerContext;
```

---

## Реализация

### 1. Инициализация метрик

```c
void performance_metrics_init(PerformanceMetrics *metrics) {
    if (!metrics) {
        return;
    }

    memset(metrics, 0, sizeof(PerformanceMetrics));
    metrics->session_start_ts = av_gettime();
    pthread_mutex_init(&metrics->mutex, NULL);

    ALOGI("📊 METRICS: Performance metrics initialized");
}
```

### 2. Измерение seek времени

```c
// В player_seek()
void player_seek(PlayerContext *ctx, double seconds, bool exact) {
    // ... существующий код ...

    // Начало seek
    pthread_mutex_lock(&ctx->metrics.mutex);
    ctx->metrics.seek.seek_start_ts = av_gettime();
    ctx->metrics.seek.seek_count++;
    pthread_mutex_unlock(&ctx->metrics.mutex);

    // ... seek логика ...
}

// В render loop после firstFrameAfterSeek
void on_first_frame_after_seek(PlayerContext *ctx) {
    // ... существующий код ...

    // Конец seek
    pthread_mutex_lock(&ctx->metrics.mutex);
    ctx->metrics.seek.seek_end_ts = av_gettime();
    ctx->metrics.seek.seek_duration_us =
        ctx->metrics.seek.seek_end_ts - ctx->metrics.seek.seek_start_ts;
    pthread_mutex_unlock(&ctx->metrics.mutex);

    // Логируем метрику
    ALOGI("📊 METRICS: Seek duration=%lld us (%.1f ms)",
          ctx->metrics.seek.seek_duration_us,
          ctx->metrics.seek.seek_duration_us / 1000.0);
}
```

### 3. Измерение TTFF (Time To First Frame)

```c
// В open_media()
int open_media(PlayerContext *ctx, const char *path) {
    // Начало prepare
    pthread_mutex_lock(&ctx->metrics.mutex);
    ctx->metrics.first_frame.prepare_start_ts = av_gettime();
    pthread_mutex_unlock(&ctx->metrics.mutex);

    // ... open_media логика ...
}

// В render loop после первого кадра
void on_first_frame_rendered(PlayerContext *ctx) {
    // ... существующий код ...

    // Конец TTFF
    pthread_mutex_lock(&ctx->metrics.mutex);
    ctx->metrics.first_frame.first_frame_ts = av_gettime();
    ctx->metrics.first_frame.ttff_us =
        ctx->metrics.first_frame.first_frame_ts -
        ctx->metrics.first_frame.prepare_start_ts;
    pthread_mutex_unlock(&ctx->metrics.mutex);

    // Логируем метрику
    ALOGI("📊 METRICS: TTFF=%lld us (%.1f ms)",
          ctx->metrics.first_frame.ttff_us,
          ctx->metrics.first_frame.ttff_us / 1000.0);
}
```

### 4. Счётчики событий

```c
// Frame drop
void on_frame_dropped(PlayerContext *ctx) {
    pthread_mutex_lock(&ctx->metrics.mutex);
    ctx->metrics.counters.frames_dropped++;
    pthread_mutex_unlock(&ctx->metrics.mutex);
}

// Frame rendered
void on_frame_rendered(PlayerContext *ctx) {
    pthread_mutex_lock(&ctx->metrics.mutex);
    ctx->metrics.counters.frames_rendered++;
    pthread_mutex_unlock(&ctx->metrics.mutex);
}

// AVSYNC stall
void on_avsync_stall(PlayerContext *ctx) {
    pthread_mutex_lock(&ctx->metrics.mutex);
    ctx->metrics.counters.avsync_stall_count++;
    pthread_mutex_unlock(&ctx->metrics.mutex);
}
```

### 5. Экспорт метрик в Flutter

```c
// В native_player_jni.c
void native_player_emit_metrics_event(PlayerContext *ctx) {
    if (!ctx) {
        return;
    }

    pthread_mutex_lock(&ctx->metrics.mutex);

    // Создаём JSON payload с метриками
    char metrics_json[1024];
    snprintf(metrics_json, sizeof(metrics_json),
             "{"
             "\"frames_rendered\":%lld,"
             "\"frames_dropped\":%lld,"
             "\"seek_count\":%d,"
             "\"seek_avg_ms\":%.1f,"
             "\"ttff_ms\":%.1f,"
             "\"current_fps\":%.1f"
             "}",
             ctx->metrics.counters.frames_rendered,
             ctx->metrics.counters.frames_dropped,
             ctx->metrics.seek.seek_count,
             ctx->metrics.seek.seek_duration_us / 1000.0,
             ctx->metrics.first_frame.ttff_us / 1000.0,
             ctx->metrics.aggregated.current_fps);

    pthread_mutex_unlock(&ctx->metrics.mutex);

    // Эмитим событие в Flutter
    // native_player_emit_event("metrics", metrics_json);

    ALOGI("📊 METRICS: Exported to Flutter: %s", metrics_json);
}
```

---

## План реализации

### Фаза 1: Базовая инфраструктура (2 часа)

1. Создать `performance_metrics.h` с структурами
2. Добавить `PerformanceMetrics` в `PlayerContext`
3. Реализовать `performance_metrics_init()`

### Фаза 2: Timing метрики (2-3 часа)

1. Измерение seek времени
2. Измерение TTFF
3. Измерение open_media времени

### Фаза 3: Event counters (1-2 часа)

1. Счётчики frames (rendered, dropped, late)
2. Счётчики AVSYNC (stall, resync, master switch)
3. Счётчики ошибок

### Фаза 4: Экспорт в Flutter (1-2 часа)

1. Создать JNI метод для экспорта метрик
2. Периодическая отправка метрик (каждые 1-5 секунд)
3. Создать Flutter виджет для отображения метрик

**Итого**: ~6-9 часов для полной реализации

---

## Преимущества

1. **Мониторинг производительности** - видим узкие места
2. **Отладка** - метрики помогают найти проблемы
3. **Оптимизация** - измеряем эффект изменений
4. **UX метрики** - TTFF, seek time критичны для пользователя
5. **Production monitoring** - можем собирать метрики с устройств пользователей

---

## Альтернативный подход (минимальный)

Если полная реализация слишком трудоёмка, можно использовать **минимальный подход**:

1. Добавить только **критические метрики**:
   - TTFF (Time To First Frame)
   - Seek duration
   - Frames dropped count

2. Логировать метрики только в ALOGI (без экспорта в Flutter)

3. Использовать простые переменные вместо структур

**Трудозатраты**: ~2-3 часа для минимального набора метрик

---

## Рекомендация

**Выбрать минимальный подход** (критические метрики):

- Быстро реализуется (2-3 часа)
- Даёт основные преимущества (TTFF, seek time)
- Не требует изменения архитектуры
- Можно расширить позже

**Полная реализация** - опционально, если нужен production monitoring.

---

## Заключение

Текущее покрытие метриками **минимальное**.

Добавление метрик улучшит:

- Мониторинг производительности
- Отладку проблем
- Оптимизацию кода
- UX (TTFF, seek time)

**Следующий шаг**: Выбрать подход (минимальный или полный) и начать реализацию.
