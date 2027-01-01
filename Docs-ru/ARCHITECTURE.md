# Структура и архитектура

## Каталоги

| Каталог | Содержимое |
|---|---|
| `src/` | Реализация C++ |
| `include/` | Заголовки, модели состояния и встроенный pl_mpeg |
| `android/` | Gradle-проект, Compose-лаунчер и SDLActivity |
| `cmake/` | Подключение платформенных зависимостей |
| `packaging/` | Android SDL-патч, исходники иконок, Sailfish desktop/launcher |
| `rpm/` | Spec для SailfishOS |
| `tools/` | Поддерживаемые инструменты сборки, конвертации и документации |
| `docs/` | Руководства и самостоятельная база опкодов |
| `.vscode/` | Общие задачи сборки и настройки C++ |

Сборки `build*`, `deps`, `artifacts`, исходные бинарники `INS`, локальные
исследования `research` и игровые профили исключены из публикации.

## Исполнение

`main.cpp` выбирает корни игры/профиля, загружает настройки и создаёт `Engine`.
`Engine` владеет SDL window/renderer, аудио и циклом событий/обновления/отрисовки.
`ScriptVM` — сцена и координатор исполнения RLD, ожидающих операций и визуального
состояния. Разделение на cpp-файлы не означает разделения владения всем состоянием.

Диспетчер в `script_vm.cpp` направляет инструкцию в группу
`script_vm_opcodes_*.cpp`. Обработчик сам меняет IP и состояние ожидания;
диспетчер не увеличивает IP второй раз. Эффекты продвигаются из update,
ввод может завершить допустимое ожидание, render отображает текущее состояние.

| Подсистема | Модули |
|---|---|
| Пути и INI | `project_paths`, `engine_config` |
| RLD и регистры | `rld_script`, `game_state`, `register_state`, `script_expression` |
| Фоны/переходы | `script_vm_background_draw`, `script_vm_layer_draw`, `script_vm_draw_zoom`, `script_vm_scene_effects`, `image_operations` |
| Камера и эффекты | `camera`, `handycam`, `script_vm_handycam`, `script_vm_weather` |
| Персонажи | `character_manager`, `character_enter`, обработчики characters |
| UI | `ui_layer_manager`, `ui_async_sequence`, `ui_fade_groups`, `ui_compositing` |
| Текст и окна | `textbox_ui`, `textbox_paging`, `config_modal`, `save_load_menu`, `script_vm_modals` |
| DLT и медиа | `delta_animation`, `script_vm_delta_surfaces`, `audio_manager`, `video_player`, `gyu_loader`, `font_resolver` |
| Сохранения | `save_storage`, `original_save_*`, `enhanced_save`, `quick_scene_state`, `script_vm_quick_*` |

## Границы состояния

Кэш исходных ресурсов отделяется от изменяемых экранных/слойных поверхностей.
CPU-изображения хранят пиксели и при необходимости индексы/палитру; SDL-текстура
является ресурсом renderer и не сериализуется. При изменении поверхности
важно проверить загрузку, кэширование, восстановление и освобождение вместе.

Ввод и обновление модальных окон проходят через `script_vm_modals.cpp`.
Завершение окна не должно повторно продвигать IP; загрузка очищает временный
результат отмены перед восстановлением сцены. Единой абстракции всех ожиданий
пока нет: ScriptVM хранит отдельные состояния эффектов и таймеров.

Native checkpoint, enhanced save и quick snapshot — разные контракты.
Нельзя менять один формат побочным эффектом рефакторинга другого.
Общие данные фаз находятся в модели снимка, платформенные указатели — вне неё.

## Платформы

Android: `MainActivity.kt` — Compose-библиотека/настройки; `Library.kt` — описания
игр, обложки и профили; `GameActivity.java` — отдельный SDL-процесс;
`android_platform.cpp` — платформенный адаптер.

Sailfish: `sailfish_presentation.*` — fullscreen, ориентация и преобразование
координат ввода; `packaging/sailfish/` — запуск и desktop-интеграция.
VM и декодеры общие. Платформенный код не должен встраивать пути конкретного
пользователя, сетевой адрес телефона или игровые сохранения.

## Отладочный мост Windows

Для [отладочного моста](DEBUG_BRIDGE.md) нужны параметр сборки CMake
`OPENEXHIBIT_DEBUG_BRIDGE=ON` и флаг запуска `--debug-bridge`.
В игровом потоке `src/engine.cpp` опрашивает канал через `src/debug_bridge.cpp`.
Мост управляет обновлениями VM и получает кадры логического размера через SDL.
Клиент `tools/debug_bridge.py` выполняет пакеты команд, рисует разметку и кодирует видео.
