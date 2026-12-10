# SailfishOS

Экспериментальный SDL2-порт использует тот же интерпретатор и декодеры,
добавляя fullscreen, touch-ввод, поворот изображения и desktop-иконку.
Текущая RPM-конфигурация рассчитана на aarch64; target SDK должен соответствовать
фактической SailfishOS. Подключение телефона для компиляции не требуется.

Нужны Sailfish SDK / sfdk, настроенный Build Engine и target с development
пакетами SDL2 >=2.0.18, SDL2_ttf >=2.20, SDL2_mixer, CMake и C++17.
Зависимости перечислены в [rpm/openexhibit.spec](../../rpm/openexhibit.spec).

В Windows с установленными SDK и MSYS2:

```powershell
.\tools\build_sailfish.ps1 -SdkRoot C:\SailfishOS -Target SailfishOS-5.0.0.62-aarch64
```

`-Stage` задаёт отдельный SDK staging-каталог, `-Bash` — путь к MSYS2 bash.
Скрипт копирует только нужные исходники, нормализует текстовые файлы в LF
и выполняет `sfdk build-init`, затем `sfdk build`. Spec собирает только
OpenEXhibit и устанавливает EXE, launcher, desktop и иконки в RPM.
Пакеты находятся в staging/build-выводе SDK; их установка выполняется отдельно.
Не используйте staging как каталог игровых ресурсов.

Тот же CMake-профиль внутри подходящего target:

```sh
cmake -S . -B build-sailfish -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DOPENEXHIBIT_SAILFISH=ON
cmake --build build-sailfish --target OpenEXhibit --parallel 1
```

Игра хранится отдельно. Desktop launcher использует `$HOME/Games/Clear`,
`OPENEXHIBIT_GAME_DIR` может задать другой путь. Профиль хранится в
`$HOME/.local/share/openexhibit/Clear`. Шрифт и регистр имён ресурсов должны
соответствовать Linux. Инструменты в репозитории не содержат адреса устройства,
паролей или ключей; сетевое подключение и установка RPM не входят в сборку.
