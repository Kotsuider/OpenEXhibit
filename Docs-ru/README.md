# Документация OpenEXhibit

- [Отладочный канал и запись кадров в Windows](DEBUG_BRIDGE.md)

## Пользователю

- [Настройка, переводы, кодировки и шрифты](CONFIGURATION.md)
- [Режимы сохранения](SAVES.md)
- [Таблица совместимости игр](../README.ru.md#совместимость-с-играми)
- [Поддержка и ограничения](COMPATIBILITY.md)
- [Android-лаунчер и обложки](ANDROID_LAUNCHER.md)

## Сборка

- [Windows / VS Code / MSYS2](build/WINDOWS.md)
- [Linux](build/LINUX.md)
- [Android](build/ANDROID.md)
- [SailfishOS](build/SAILFISH.md)

[GitHub Actions](https://github.com/Kotsuider/OpenEXhibit/actions/workflows/build.yml)
собирает EXE для Windows x64, отладочный APK для Android arm64 и RPM для
SailfishOS aarch64. Пакеты доступны в разделе **Artifacts** каждого запуска.
После успешной сборки при push в `main` появляется
[предварительный выпуск](https://github.com/Kotsuider/OpenEXhibit/releases)
с контрольными суммами и материалами для повторной линковки Windows EXE.
APK подписан отладочным ключом CI.

## Разработка

- [Архитектура и структура каталогов](ARCHITECTURE.md)
- [Форматы ресурсов](FORMATS.md)
- [Инструменты](TOOLS.md)
- [Состав публичного репозитория](REPOSITORY.md)
- [Правила изменений](CONTRIBUTING.md)

## База опкодов

[Отдельный раздел](opcodes/README.md) описывает коды по порядку, известные формы
записи, параметры, общие алгоритмы и ограничения. [Формат инструкции](opcodes/FORMAT.md)
объясняет дескриптор, версии, целые/строковые аргументы и порядок CSV.
База доступна без игры и исследовательских бинарников. Отчёты прогонов,
проверочные сценарии и история пользовательских наблюдений в неё не входят.

Английская версия: [docs/README.md](../docs/README.md).
