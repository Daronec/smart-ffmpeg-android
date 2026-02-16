# Установка Doxygen на Windows

## Вариант 1: Chocolatey (рекомендуется)

**Требуется**: Права администратора

1. Откройте PowerShell **от имени администратора**
2. Выполните:

```powershell
choco install doxygen.install -y
```

## Вариант 2: Скачать установщик

1. Перейдите на официальный сайт: https://www.doxygen.nl/download.html
2. Скачайте Windows installer (например, `doxygen-1.9.8-setup.exe`)
3. Запустите установщик
4. Следуйте инструкциям мастера установки

## Вариант 3: Portable версия (без установки)

1. Скачайте portable версию: https://www.doxygen.nl/download.html
2. Распакуйте архив в любую папку (например, `C:\Tools\doxygen`)
3. Добавьте путь к `doxygen.exe` в PATH:
   ```powershell
   $env:Path += ";C:\Tools\doxygen\bin"
   ```

## Проверка установки

```powershell
doxygen --version
```

Должно вывести версию, например: `1.9.8`

## Генерация документации

После установки:

```bash
cd C:\Work\smart_video\native\smart-ffmpeg-android\docs
doxygen Doxyfile
```

Документация будет сгенерирована в `docs/output/html/index.html`

## Альтернатива: Онлайн просмотр

Если не хотите устанавливать Doxygen, документация уже добавлена в исходный код в виде комментариев и доступна для чтения прямо в файлах:

- `src/main/cpp/ffmpeg_bridge.cpp`
- `src/main/cpp/ffmpeg_bridge_jni.c`

## Troubleshooting

### Ошибка "Access Denied"

Запустите PowerShell от имени администратора:

1. Найдите PowerShell в меню Пуск
2. Правый клик → "Запуск от имени администратора"
3. Повторите команду установки

### Doxygen не найден после установки

Перезапустите PowerShell или добавьте путь в PATH вручную.
