# Стандартизация логирования FFmpeg Player

**Дата**: 2026-02-17  
**Статус**: Анализ завершён, рекомендации готовы

---

## Текущее состояние

Код FFmpeg Player уже использует **эмодзи-префиксы** для логирования, но **не стандартизированы**.

### Найденные эмодзи-префиксы (20+ вариантов):

| Эмодзи | Текущее использование                 | Количество |
| ------ | ------------------------------------- | ---------- |
| ✅     | Успешные операции                     | ~150+      |
| ❌     | Ошибки, ASSERT failures               | ~80+       |
| ⚠️     | Предупреждения, frame drops           | ~60+       |
| 🔥     | Критические исправления (комментарии) | ~200+      |
| 🔍     | Seek операции, диагностика            | ~50+       |
| 🎬     | Первый кадр, render события           | ~30+       |
| 🔄     | Lifecycle события, переключения       | ~40+       |
| 📦     | Demux, packet операции                | ~20+       |
| 🚨     | AVSYNC проблемы, stall detection      | ~25+       |
| 🔒     | Защитные проверки, locks              | ~15+       |
| 🧹     | Cleanup, освобождение ресурсов        | ~10+       |
| 🔁     | Resync, recovery операции             | ~8+        |
| ⏱️     | Метрики времени                       | ~5+        |
| 📊     | Диагностические данные                | ~3+        |

### Проблемы текущего подхода:

1. **Нет единого стандарта** - разные разработчики используют разные эмодзи
2. **Дублирование** - одно и то же событие может иметь разные префиксы
3. **Нет фильтрации по компонентам** - сложно найти логи конкретного модуля
4. **Нет уровней логирования** - все ALOGI/ALOGE/ALOGW смешаны

---

## Рекомендуемая стандартизация

### 1. Стандартные эмодзи-префиксы по категориям

#### Уровни логирования (Level):

- ✅ **SUCCESS** - успешные операции (ALOGI)
- ⚠️ **WARNING** - предупреждения (ALOGW)
- ❌ **ERROR** - ошибки (ALOGE)
- 🔍 **DEBUG** - отладочная информация (ALOGD)
- 📊 **METRICS** - метрики производительности (ALOGI)

#### Компоненты (Component):

- 🎬 **RENDER** - video render операции
- 🔊 **AUDIO** - audio операции
- 📦 **DEMUX** - demux/packet операции
- 🎞️ **DECODE** - decode операции
- 🔄 **LIFECYCLE** - lifecycle события
- 🔍 **SEEK** - seek операции
- 🚨 **AVSYNC** - AVSYNC события
- 🔒 **SYNC** - синхронизация, locks
- 🧹 **CLEANUP** - освобождение ресурсов
- ⚡ **EGL** - EGL/OpenGL операции

### 2. Формат логирования

**Стандартный формат**:

```c
ALOG[LEVEL]("[EMOJI] [COMPONENT]: message", args...);
```

**Примеры**:

```c
// Успешная операция
ALOGI("✅ RENDER: First frame rendered (pts=%.3f)", pts);

// Предупреждение
ALOGW("⚠️ AVSYNC: Video ahead of audio (diff=%.3f)", diff);

// Ошибка
ALOGE("❌ EGL: Failed to create surface (error=%d)", error);

// Отладка
ALOGD("🔍 SEEK: Target PTS=%.3f, current=%.3f", target, current);

// Метрики
ALOGI("📊 METRICS: Seek duration=%lld ms", elapsed);
```

### 3. Макросы для упрощения

Создать макросы для стандартизированного логирования:

```c
// В ffmpeg_player.h или отдельном logging.h

// Success logs
#define LOG_SUCCESS(component, fmt, ...) \
    ALOGI("✅ " component ": " fmt, ##__VA_ARGS__)

// Warning logs
#define LOG_WARNING(component, fmt, ...) \
    ALOGW("⚠️ " component ": " fmt, ##__VA_ARGS__)

// Error logs
#define LOG_ERROR(component, fmt, ...) \
    ALOGE("❌ " component ": " fmt, ##__VA_ARGS__)

// Debug logs (только в DEBUG режиме)
#ifdef DEBUG
#define LOG_DEBUG(component, fmt, ...) \
    ALOGD("🔍 " component ": " fmt, ##__VA_ARGS__)
#else
#define LOG_DEBUG(component, fmt, ...) ((void)0)
#endif

// Metrics logs
#define LOG_METRICS(component, fmt, ...) \
    ALOGI("📊 " component ": " fmt, ##__VA_ARGS__)

// Component-specific macros
#define LOG_RENDER_SUCCESS(fmt, ...) LOG_SUCCESS("RENDER", fmt, ##__VA_ARGS__)
#define LOG_RENDER_WARNING(fmt, ...) LOG_WARNING("RENDER", fmt, ##__VA_ARGS__)
#define LOG_RENDER_ERROR(fmt, ...) LOG_ERROR("RENDER", fmt, ##__VA_ARGS__)

#define LOG_AVSYNC_SUCCESS(fmt, ...) LOG_SUCCESS("AVSYNC", fmt, ##__VA_ARGS__)
#define LOG_AVSYNC_WARNING(fmt, ...) LOG_WARNING("AVSYNC", fmt, ##__VA_ARGS__)
#define LOG_AVSYNC_ERROR(fmt, ...) LOG_ERROR("AVSYNC", fmt, ##__VA_ARGS__)

#define LOG_SEEK_SUCCESS(fmt, ...) LOG_SUCCESS("SEEK", fmt, ##__VA_ARGS__)
#define LOG_SEEK_WARNING(fmt, ...) LOG_WARNING("SEEK", fmt, ##__VA_ARGS__)
#define LOG_SEEK_ERROR(fmt, ...) LOG_ERROR("SEEK", fmt, ##__VA_ARGS__)

#define LOG_EGL_SUCCESS(fmt, ...) LOG_SUCCESS("EGL", fmt, ##__VA_ARGS__)
#define LOG_EGL_WARNING(fmt, ...) LOG_WARNING("EGL", fmt, ##__VA_ARGS__)
#define LOG_EGL_ERROR(fmt, ...) LOG_ERROR("EGL", fmt, ##__VA_ARGS__)
```

### 4. Примеры использования

**До стандартизации**:

```c
ALOGI("✅ First frame rendered and event emitted");
ALOGW("⚠️ FRAME DROP: video ahead of audio (drop, diff=%.3f > threshold=%.3f)", diff, AVSYNC_THRESHOLD);
ALOGE("❌ SEEK_ASSERT FAILED: audio clock still valid before seek (FATAL)");
ALOGI("🔍 SEEK-GATE: Seek requested: %.3f seconds", seconds);
```

**После стандартизации**:

```c
LOG_RENDER_SUCCESS("First frame rendered and event emitted");
LOG_AVSYNC_WARNING("Frame drop - video ahead of audio (diff=%.3f > threshold=%.3f)", diff, AVSYNC_THRESHOLD);
LOG_SEEK_ERROR("ASSERT FAILED: audio clock still valid before seek (FATAL)");
LOG_SEEK_DEBUG("Seek requested: %.3f seconds", seconds);
```

### 5. Фильтрация логов

С новым форматом легко фильтровать логи:

```bash
# Все RENDER логи
adb logcat | grep "RENDER:"

# Все AVSYNC предупреждения
adb logcat | grep "⚠️ AVSYNC:"

# Все ошибки
adb logcat | grep "❌"

# Все успешные операции
adb logcat | grep "✅"

# Все метрики
adb logcat | grep "📊"
```

---

## План миграции

### Фаза 1: Создание макросов (1 час)

1. Создать `logging.h` с макросами
2. Добавить include в основные файлы

### Фаза 2: Миграция критических компонентов (3-4 часа)

1. `ffmpeg_player.c` - SEEK, DEMUX логи
2. `avsync.c` - AVSYNC логи
3. `video_render_gl.c` - RENDER, EGL логи
4. `ffmpeg_player_lifecycle.c` - LIFECYCLE логи

### Фаза 3: Миграция остальных компонентов (2-3 часа)

1. `audio_renderer.c` - AUDIO логи
2. `video_renderer.c` - DECODE логи
3. Остальные файлы

### Фаза 4: Тестирование и документация (1 час)

1. Проверить фильтрацию логов
2. Обновить документацию
3. Создать примеры использования

**Итого**: ~7-9 часов для полной миграции

---

## Преимущества стандартизации

1. **Единообразие** - все логи следуют одному формату
2. **Фильтрация** - легко найти логи конкретного компонента
3. **Читаемость** - эмодзи делают логи визуально различимыми
4. **Производительность** - DEBUG логи отключаются в release
5. **Maintainability** - новые разработчики сразу понимают формат

---

## Альтернативный подход (минимальный)

Если полная миграция слишком трудоёмка, можно использовать **минимальный подход**:

1. Оставить текущие логи как есть
2. Добавить только **component prefix** в критических местах:

   ```c
   ALOGI("✅ [RENDER] First frame rendered");
   ALOGW("⚠️ [AVSYNC] Video ahead of audio");
   ALOGE("❌ [SEEK] ASSERT FAILED");
   ```

3. Это даст 80% преимуществ при 20% усилий

**Трудозатраты**: ~2-3 часа для добавления префиксов в критические места

---

## Рекомендация

**Выбрать минимальный подход** (добавить component prefix):

- Быстро реализуется (2-3 часа)
- Даёт основные преимущества (фильтрация по компонентам)
- Не требует изменения всех логов
- Можно мигрировать постепенно

**Полная миграция** - опционально, если нужна максимальная стандартизация.

---

## Заключение

Текущее логирование уже **хорошее** (эмодзи-префиксы используются активно).

Стандартизация улучшит:

- Фильтрацию логов по компонентам
- Единообразие формата
- Maintainability кода

**Следующий шаг**: Выбрать подход (минимальный или полный) и начать миграцию.
