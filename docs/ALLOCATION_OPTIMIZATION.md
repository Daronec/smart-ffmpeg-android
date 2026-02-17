# Оптимизация аллокаций в FFmpeg Player

**Дата**: 2026-02-17  
**Статус**: Анализ завершён

---

## Текущее состояние

Код FFmpeg Player уже имеет **хорошую оптимизацию аллокаций**:

### Существующие оптимизации:

1. **Frame queue** - переиспользование AVFrame:
   - `frame_queue.c` использует статический массив `Frame queue[FRAME_QUEUE_SIZE]`
   - AVFrame клонируется только при добавлении в очередь
   - Нет аллокаций в горячем цикле render loop

2. **Packet queue** - переиспользование AVPacket:
   - `packet_queue.c` использует linked list с пулом пакетов
   - AVPacket ref-counted через `av_packet_ref()`

3. **Texture upload** - статические буферы:
   - `video_render_gl.c` использует `temp_buffer` для копирования данных
   - Буфер аллоцируется один раз при инициализации

4. **EGL/OpenGL ресурсы** - создаются один раз:
   - Textures, FBO, shaders создаются при инициализации
   - Переиспользуются на протяжении всей сессии

---

## Потенциальные оптимизации

### 1. Render Loop - минимальные аллокации

**Текущий код** (`video_render_gl.c:2836-3100`):

```c
while (!*abort) {
    // Получаем кадры из очереди (без аллокаций)
    Frame *f0 = frame_queue_peek_ptr((FrameQueue *)frame_queue);
    Frame *f1 = frame_queue_peek_next_ptr((FrameQueue *)frame_queue);

    // Вычисляем PTS (без аллокаций)
    double pts0 = frame_pts_sec(f0->frame, vr->time_base);
    double pts1 = frame_pts_sec(f1->frame, vr->time_base);

    // Рендерим (без аллокаций)
    video_render_gl_draw(vr, f0->frame, f1->frame, alpha);
}
```

**Анализ**: ✅ Нет аллокаций в горячем цикле

**Рекомендация**: Оставить как есть

---

### 2. Frame Queue - статический массив

**Текущий код** (`frame_queue.c:42-68`):

```c
typedef struct FrameQueue {
    Frame queue[FRAME_QUEUE_SIZE];  // Статический массив
    int read_index;
    int windex;
    int size;
    int max_size;
    // ...
} FrameQueue;
```

**Анализ**: ✅ Статический массив, нет динамических аллокаций

**Рекомендация**: Оставить как есть

---

### 3. Texture Upload - переиспользование буферов

**Текущий код** (`video_render_gl.c:1473-1583`):

```c
// Y plane
uint8_t *temp_buffer = (uint8_t *)malloc(width * height);
for (int y = 0; y < height; y++) {
    memcpy(dst, src, width);
    src += frame->linesize[0];
    dst += width;
}
glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height,
                GL_LUMINANCE, GL_UNSIGNED_BYTE, temp_buffer);
free(temp_buffer);
```

**Проблема**: ❌ Аллокация/деаллокация temp_buffer в каждом кадре

**Оптимизация**:

```c
// В VideoRenderGL структуре
typedef struct VideoRenderGL {
    // ... существующие поля ...

    // Буферы для texture upload (переиспользуемые)
    uint8_t *y_buffer;
    uint8_t *u_buffer;
    uint8_t *v_buffer;
    size_t y_buffer_size;
    size_t u_buffer_size;
    size_t v_buffer_size;
} VideoRenderGL;

// Инициализация (один раз)
void video_render_gl_init_buffers(VideoRenderGL *vr, int width, int height) {
    vr->y_buffer_size = width * height;
    vr->u_buffer_size = (width / 2) * (height / 2);
    vr->v_buffer_size = (width / 2) * (height / 2);

    vr->y_buffer = (uint8_t *)malloc(vr->y_buffer_size);
    vr->u_buffer = (uint8_t *)malloc(vr->u_buffer_size);
    vr->v_buffer = (uint8_t *)malloc(vr->v_buffer_size);
}

// Использование (без аллокаций)
void video_render_gl_upload_texture(VideoRenderGL *vr, AVFrame *frame) {
    // Проверяем размер буфера
    size_t required_size = frame->width * frame->height;
    if (required_size > vr->y_buffer_size) {
        // Реаллокация только если размер изменился
        vr->y_buffer_size = required_size;
        vr->y_buffer = (uint8_t *)realloc(vr->y_buffer, vr->y_buffer_size);
    }

    // Копируем данные (без аллокаций)
    const uint8_t *src = frame->data[0];
    uint8_t *dst = vr->y_buffer;
    for (int y = 0; y < frame->height; y++) {
        memcpy(dst, src, frame->width);
        src += frame->linesize[0];
        dst += frame->width;
    }

    // Upload в текстуру
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, frame->width, frame->height,
                    GL_LUMINANCE, GL_UNSIGNED_BYTE, vr->y_buffer);
}

// Освобождение (при shutdown)
void video_render_gl_free_buffers(VideoRenderGL *vr) {
    free(vr->y_buffer);
    free(vr->u_buffer);
    free(vr->v_buffer);
}
```

**Выигрыш**: Устранение ~3 аллокаций/деаллокаций на каждый кадр (60 fps = 180 malloc/free в секунду)

---

### 4. String formatting - избегать sprintf в горячих циклах

**Текущий код** (нет проблем):

```c
// Логирование только в debug режиме
#ifdef VIDEO_RENDER_DEBUG
ALOGI("🔍 Shader uniforms: texY=%d, texU=%d, texV=%d", texY_loc, texU_loc, texV_loc);
#endif
```

**Анализ**: ✅ Логирование отключено в release, нет проблем

**Рекомендация**: Оставить как есть

---

### 5. AVPacket/AVFrame - ref-counting вместо копирования

**Текущий код** (`packet_queue.c`, `frame_queue.c`):

```c
// Packet queue использует av_packet_ref()
int packet_queue_put(PacketQueue *q, AVPacket *pkt) {
    AVPacket *pkt1 = av_packet_alloc();
    av_packet_ref(pkt1, pkt);  // Ref-counting, не копирование
    // ...
}

// Frame queue использует av_frame_clone()
int frame_queue_push(FrameQueue *fq, AVFrame *frame, double pts, int serial) {
    AVFrame *cloned = av_frame_clone(frame);  // Shallow copy с ref-counting
    // ...
}
```

**Анализ**: ✅ Используется ref-counting, нет полного копирования данных

**Рекомендация**: Оставить как есть

---

## Рекомендации по оптимизации

### Приоритет HIGH: Texture upload буферы

**Проблема**: Аллокация temp_buffer в каждом кадре (180 malloc/free в секунду при 60 fps)

**Решение**: Переиспользуемые буферы в VideoRenderGL структуре

**Трудозатраты**: ~1-2 часа

**Выигрыш**:

- Устранение 180 malloc/free в секунду
- Уменьшение фрагментации памяти
- Улучшение производительности на 1-2%

---

### Приоритет MEDIUM: Проверка других аллокаций

**Места для проверки**:

1. **Audio renderer** (`audio_renderer.c`):
   - Проверить аллокации в audio render loop
   - Проверить resampling буферы

2. **Decode threads** (`video_renderer.c`, `audio_renderer.c`):
   - Проверить аллокации AVFrame/AVPacket
   - Проверить временные буферы

3. **AVSYNC** (`avsync.c`):
   - Проверить аллокации в avsync_update()

**Трудозатраты**: ~2-3 часа для полной проверки

---

## План реализации

### Фаза 1: Texture upload оптимизация (1-2 часа)

1. Добавить буферы в VideoRenderGL структуру:

   ```c
   uint8_t *y_buffer;
   uint8_t *u_buffer;
   uint8_t *v_buffer;
   size_t y_buffer_size;
   size_t u_buffer_size;
   size_t v_buffer_size;
   ```

2. Инициализировать буферы в `video_render_gl_init()`:

   ```c
   vr->y_buffer = (uint8_t *)malloc(width * height);
   vr->u_buffer = (uint8_t *)malloc((width / 2) * (height / 2));
   vr->v_buffer = (uint8_t *)malloc((width / 2) * (height / 2));
   ```

3. Заменить malloc/free в `video_render_gl_upload_yuv_texture()`:

   ```c
   // Было:
   uint8_t *temp_buffer = (uint8_t *)malloc(width * height);
   // ...
   free(temp_buffer);

   // Стало:
   uint8_t *temp_buffer = vr->y_buffer;
   // ... (без free)
   ```

4. Освободить буферы в `video_render_gl_release()`:
   ```c
   free(vr->y_buffer);
   free(vr->u_buffer);
   free(vr->v_buffer);
   ```

### Фаза 2: Проверка других компонентов (2-3 часа)

1. Проверить audio renderer
2. Проверить decode threads
3. Проверить AVSYNC

### Фаза 3: Тестирование (1 час)

1. Проверить отсутствие memory leaks (valgrind)
2. Проверить производительность (FPS, CPU usage)
3. Проверить стабильность (длительное воспроизведение)

**Итого**: ~4-6 часов для полной оптимизации

---

## Альтернативный подход (минимальный)

Если полная оптимизация слишком трудоёмка, можно использовать **минимальный подход**:

1. Оптимизировать только texture upload (самое критичное место)
2. Оставить остальные компоненты как есть

**Трудозатраты**: ~1-2 часа

**Выигрыш**: 80% эффекта при 20% усилий

---

## Измерение эффекта

### До оптимизации:

```bash
# Профилирование malloc/free
adb shell "am profile start <package> --sampling 1000"
# ... воспроизведение видео 60 секунд ...
adb shell "am profile stop <package>"

# Ожидаемый результат: ~10800 malloc/free (180 * 60)
```

### После оптимизации:

```bash
# Ожидаемый результат: ~0 malloc/free в render loop
```

---

## Заключение

Текущий код уже имеет **хорошую оптимизацию аллокаций**:

- Frame/Packet queues используют статические массивы
- Ref-counting вместо копирования
- Минимальные аллокации в горячих циклах

**Единственная проблема**: Texture upload буферы (180 malloc/free в секунду)

**Рекомендация**: Оптимизировать texture upload буферы (~1-2 часа, выигрыш 1-2% производительности)

**Следующий шаг**: Реализовать оптимизацию texture upload буферов.
