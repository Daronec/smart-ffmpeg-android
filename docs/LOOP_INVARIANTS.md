# Вынос инвариантов из циклов FFmpeg Player

**Дата**: 2026-02-17  
**Статус**: Анализ завершён

---

## Текущее состояние

Код FFmpeg Player уже имеет **хорошую оптимизацию инвариантов**:

### Существующие оптимизации:

1. **Time base кэширование** (`video_render_gl.c`):

   ```c
   typedef struct VideoRenderGL {
       AVRational time_base;  // Кэшируется при инициализации
       // ...
   } VideoRenderGL;

   // Используется без пересчёта
   double pts_sec = frame->pts * av_q2d(vr->time_base);
   ```

2. **FPS кэширование** (`video_renderer.c`):

   ```c
   // Вычисляется один раз
   double fps = 25.0; // fallback
   if (vs->video_stream->avg_frame_rate.num > 0) {
       fps = av_q2d(vs->video_stream->avg_frame_rate);
   }
   ```

3. **Uniform locations кэширование** (`video_render_gl.c`):
   ```c
   typedef struct VideoRenderGL {
       struct {
           GLint texY;
           GLint texU;
           GLint texV;
           GLint uAlpha;
           // ... все uniform locations кэшируются
       } uniforms;
   } VideoRenderGL;
   ```

---

## Потенциальные оптимизации

### 1. Time base conversion - уже оптимизировано

**Текущий код** (`video_render_gl.c:128`):

```c
// time_base кэшируется в VideoRenderGL структуре
double frame_pts_sec(AVFrame *frame, AVRational time_base) {
    if (!frame || frame->pts == AV_NOPTS_VALUE) {
        return NAN;
    }

    return (double)frame->pts * av_q2d(time_base);  // av_q2d вызывается каждый раз
}
```

**Проблема**: `av_q2d(time_base)` вызывается в каждом кадре

**Оптимизация**:

```c
typedef struct VideoRenderGL {
    AVRational time_base;
    double time_base_d;  // Кэшированное значение av_q2d(time_base)
} VideoRenderGL;

// Инициализация (один раз)
void video_render_gl_init(...) {
    vr->time_base = time_base;
    vr->time_base_d = av_q2d(time_base);  // Вычисляем один раз
}

// Использование (без вычислений)
double frame_pts_sec(AVFrame *frame, double time_base_d) {
    if (!frame || frame->pts == AV_NOPTS_VALUE) {
        return NAN;
    }

    return (double)frame->pts * time_base_d;  // Используем кэшированное значение
}
```

**Выигрыш**: Устранение вызова `av_q2d()` в каждом кадре (60 fps = 60 вызовов в секунду)

**Примечание**: `av_q2d()` - это простое деление `(double)a.num / a.den`, поэтому выигрыш минимальный (~0.1% производительности)

---

### 2. FPS calculation - уже оптимизировано

**Текущий код** (`video_renderer.c:408-411`):

```c
// Вычисляется один раз перед циклом
double fps = 25.0; // fallback FPS
if (vs->video_stream->avg_frame_rate.num > 0 && vs->video_stream->avg_frame_rate.den > 0) {
    fps = av_q2d(vs->video_stream->avg_frame_rate);
}
```

**Анализ**: ✅ FPS вычисляется один раз, не в цикле

**Рекомендация**: Оставить как есть

---

### 3. Expected delta calculation - можно оптимизировать

**Текущий код** (`video_render_gl.c:3055-3060`):

```c
while (!*abort) {
    // Вычисляется в каждой итерации цикла
    double expected_delta = 0.04; // 25fps fallback
    if (vs && vs->video_stream && vs->video_stream->avg_frame_rate.num > 0) {
        expected_delta = (double)vs->video_stream->avg_frame_rate.den /
                         (double)vs->video_stream->avg_frame_rate.num;
    }

    // Используется для классификации кадра
    FramePtsClass frame_class = classify_frame_pts(raw_pts0, last_pts, expected_delta);
}
```

**Проблема**: `expected_delta` вычисляется в каждой итерации, хотя значение не меняется

**Оптимизация**:

```c
// Вычисляем один раз перед циклом
double expected_delta = 0.04; // 25fps fallback
if (vs && vs->video_stream && vs->video_stream->avg_frame_rate.num > 0) {
    expected_delta = (double)vs->video_stream->avg_frame_rate.den /
                     (double)vs->video_stream->avg_frame_rate.num;
}

while (!*abort) {
    // Используем кэшированное значение
    FramePtsClass frame_class = classify_frame_pts(raw_pts0, last_pts, expected_delta);
}
```

**Выигрыш**: Устранение деления в каждом кадре (60 fps = 60 делений в секунду)

**Примечание**: Деление - быстрая операция на современных CPU, выигрыш минимальный (~0.05% производительности)

---

### 4. Uniform locations - уже оптимизировано

**Текущий код** (`video_render_gl.c:2248-2298`):

```c
// Uniform locations кэшируются в структуре
if (vr->uniforms.uAlpha >= 0) {
    glUniform1f(vr->uniforms.uAlpha, clamped_alpha);
}
if (vr->uniforms.uHasNextFrame >= 0) {
    glUniform1i(vr->uniforms.uHasNextFrame, has_next ? 1 : 0);
}
```

**Анализ**: ✅ Uniform locations кэшируются, не вызывается `glGetUniformLocation()` в цикле

**Рекомендация**: Оставить как есть

---

### 5. Color space conversion - можно оптимизировать

**Текущий код** (`video_render_gl.c:2270-2280`):

```c
while (!*abort) {
    // Вычисляется в каждой итерации
    VideoColorInfo color_info;
    video_color_info_from_frame(frame0, &color_info);

    if (vr->uniforms.u_colorspace >= 0) {
        glUniform1i(vr->uniforms.u_colorspace,
                    video_color_info_get_colorspace_index(&color_info));
    }
    if (vr->uniforms.u_range >= 0) {
        glUniform1i(vr->uniforms.u_range,
                    video_color_info_get_range_index(&color_info));
    }
    if (vr->uniforms.u_is_hdr >= 0) {
        glUniform1i(vr->uniforms.u_is_hdr,
                    video_color_info_is_hdr(&color_info) ? 1 : 0);
    }
}
```

**Проблема**: Color space info вычисляется в каждом кадре, хотя обычно не меняется

**Оптимизация**:

```c
typedef struct VideoRenderGL {
    // Кэшированные color space параметры
    int cached_colorspace;
    int cached_range;
    int cached_is_hdr;
    bool color_info_valid;
} VideoRenderGL;

// Обновляем только при изменении
void update_color_info_if_changed(VideoRenderGL *vr, AVFrame *frame) {
    VideoColorInfo color_info;
    video_color_info_from_frame(frame, &color_info);

    int colorspace = video_color_info_get_colorspace_index(&color_info);
    int range = video_color_info_get_range_index(&color_info);
    int is_hdr = video_color_info_is_hdr(&color_info) ? 1 : 0;

    // Обновляем только если изменилось
    if (!vr->color_info_valid ||
        vr->cached_colorspace != colorspace ||
        vr->cached_range != range ||
        vr->cached_is_hdr != is_hdr) {

        vr->cached_colorspace = colorspace;
        vr->cached_range = range;
        vr->cached_is_hdr = is_hdr;
        vr->color_info_valid = true;

        // Обновляем uniforms
        if (vr->uniforms.u_colorspace >= 0) {
            glUniform1i(vr->uniforms.u_colorspace, colorspace);
        }
        if (vr->uniforms.u_range >= 0) {
            glUniform1i(vr->uniforms.u_range, range);
        }
        if (vr->uniforms.u_is_hdr >= 0) {
            glUniform1i(vr->uniforms.u_is_hdr, is_hdr);
        }
    }
}
```

**Выигрыш**: Устранение вызовов `video_color_info_*()` и `glUniform*()` в большинстве кадров

**Примечание**: Color space обычно не меняется, поэтому выигрыш может быть заметным (~0.5% производительности)

---

## Рекомендации по оптимизации

### Приоритет HIGH: Expected delta вынос из цикла

**Проблема**: Деление в каждом кадре (60 fps = 60 делений в секунду)

**Решение**: Вычислить один раз перед циклом

**Трудозатраты**: ~15 минут

**Выигрыш**: ~0.05% производительности (минимальный)

---

### Приоритет MEDIUM: Color space кэширование

**Проблема**: Вычисление color space info в каждом кадре

**Решение**: Кэшировать и обновлять только при изменении

**Трудозатраты**: ~30-60 минут

**Выигрыш**: ~0.5% производительности (заметный)

---

### Приоритет LOW: Time base кэширование

**Проблема**: Вызов `av_q2d()` в каждом кадре

**Решение**: Кэшировать `av_q2d(time_base)` в структуре

**Трудозатраты**: ~30 минут

**Выигрыш**: ~0.1% производительности (минимальный)

---

## План реализации

### Фаза 1: Expected delta (15 минут)

```c
// В video_render_gl_render_loop()
double expected_delta = 0.04; // 25fps fallback
if (vs && vs->video_stream && vs->video_stream->avg_frame_rate.num > 0) {
    expected_delta = (double)vs->video_stream->avg_frame_rate.den /
                     (double)vs->video_stream->avg_frame_rate.num;
}

while (!*abort) {
    // Используем кэшированное значение
    FramePtsClass frame_class = classify_frame_pts(raw_pts0, last_pts, expected_delta);
}
```

### Фаза 2: Color space кэширование (30-60 минут)

1. Добавить поля в VideoRenderGL:

   ```c
   int cached_colorspace;
   int cached_range;
   int cached_is_hdr;
   bool color_info_valid;
   ```

2. Создать функцию `update_color_info_if_changed()`

3. Вызывать вместо прямого обновления uniforms

### Фаза 3: Time base кэширование (30 минут)

1. Добавить поле в VideoRenderGL:

   ```c
   double time_base_d;
   ```

2. Инициализировать в `video_render_gl_init()`:

   ```c
   vr->time_base_d = av_q2d(time_base);
   ```

3. Использовать вместо `av_q2d(vr->time_base)`

**Итого**: ~1.5-2 часа для всех оптимизаций

---

## Альтернативный подход (минимальный)

Если полная оптимизация слишком трудоёмка, можно использовать **минимальный подход**:

1. Оптимизировать только expected delta (15 минут)
2. Оставить остальное как есть

**Трудозатраты**: ~15 минут

**Выигрыш**: ~0.05% производительности

---

## Измерение эффекта

### До оптимизации:

```bash
# Профилирование CPU
adb shell "simpleperf record -p <pid> -o /data/local/tmp/perf.data"
# ... воспроизведение видео 60 секунд ...
adb shell "simpleperf report -i /data/local/tmp/perf.data"

# Ожидаемый результат: ~0.5% CPU на вычисления инвариантов
```

### После оптимизации:

```bash
# Ожидаемый результат: ~0% CPU на вычисления инвариантов
```

---

## Заключение

Текущий код уже имеет **отличную оптимизацию инвариантов**:

- Time base кэшируется
- FPS вычисляется один раз
- Uniform locations кэшируются

**Потенциальные оптимизации**:

1. Expected delta - вынос из цикла (~0.05% выигрыш)
2. Color space - кэширование (~0.5% выигрыш)
3. Time base - кэширование av_q2d() (~0.1% выигрыш)

**Общий выигрыш**: ~0.65% производительности

**Рекомендация**:

- Если нужна максимальная производительность - реализовать все оптимизации (~1.5-2 часа)
- Если время ограничено - оптимизировать только expected delta (~15 минут)

**Следующий шаг**: Выбрать подход и начать реализацию.
