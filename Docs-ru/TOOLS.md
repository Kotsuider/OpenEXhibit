# Инструменты

Инструменты запускаются явно; подготовка/сборка сама не запускает новеллу.
Python-инструменты рассчитаны на Python 3.10+. Отдельные скрипты с внешними
пакетами перечисляют их ниже.

| Инструмент | Назначение |
|---|---|
| `build_msys2.ps1` | Windows DLL/standalone сборка |
| `tools/verify_windows_imports.ps1` | Статическая проверка PE-импортов standalone EXE |
| `tools/build_android.ps1`, `prepare_android.py` | Получение закреплённых исходников, SDL-патч, сборка APK |
| `tools/build_sailfish.ps1` | SDK staging и RPM через sfdk |
| `tools/render_android_icons.py`, `render_sailfish_icons.py` | Рендер собственных SVG-иконок; resvg-py |
| `tools/gyu_converter.py`, `gyu_converter.bat` | GYU ↔ PNG |
| `tools/dump_gyu.cpp` | Дополнительная C++ утилита дампа GYU; target `dump_gyu` при `OPENEXHIBIT_BUILD_TOOLS=ON` |
| `tools/update_opcode_index.py` | Индекс базы из публичного catalog.json |
| `tools/check_docs.py` | Статический аудит локальных Markdown-ссылок и состава базы |
| `tools/export_source.py` | Исходный пакет по явному списку файлов, ZIP и SHA-256 manifest |

## GYU ↔ PNG

Для PNG установите Pillow: `python -m pip install Pillow`. Встроенный fallback
не заменяет полную поддержку всех PNG-режимов Pillow.

```sh
python tools/gyu_converter.py image.gyu image.png
python tools/gyu_converter.py unpack original-gyu exported-png
python tools/gyu_converter.py pack translated-png output-gyu -t original-gyu
```

Для сохранения исходного формата используйте каталог GYU-шаблонов через `-t`;
геометрия должна совпадать. Пишите в отдельный output, не поверх оригиналов.
Отсутствующий/неподходящий шаблон — ошибка, не повод молча менять формат.
Файлы `*.alpha.png` пропускаются при пакетной упаковке.

Конвертер сохраняет RGB и не делает белый индекс255 прозрачным автоматически.
Coverage интерфейсных кнопок может находиться в родительской маске, а не GYU
кнопки. Экспорт без восстановления этой связи не является окончательным видом
UI; новая форма текста может потребовать правки родительской маски.

Ограничения: не все режимы UNGYU/0x0800 и 32-битные разновидности реализованы
в конвертере; возможности runtime GyuLoader шире. PNG→GYU не подтверждает
полную эквивалентность произвольного исходного файла.

Разовые скрипты конкретного перевода, генераторы старых проверок и сырые
дизассемблерные инвентаризации не входят в поддерживаемый инструментарий.
