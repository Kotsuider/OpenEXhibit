# Linux

Нужны C++17-компилятор, CMake 3.16+, Ninja, pkg-config и development-пакеты
SDL2 >=2.0.18, SDL2_ttf >=2.20, SDL2_mixer. Также нужны Threads и Iconv;
на glibc Iconv обычно входит в системную библиотеку.

Пример имён пакетов Debian/Ubuntu:

```sh
sudo apt install build-essential cmake ninja-build pkg-config libsdl2-dev libsdl2-ttf-dev libsdl2-mixer-dev
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux --target OpenEXhibit --parallel 4
./build-linux/OpenEXhibit --game /path/to/Clear --user-data /path/to/profile
```

Имена и минимальные версии пакетов зависят от дистрибутива. Самостоятельный
Linux desktop имеет общий UNIX-путь сборки с Sailfish; это не утверждение
о проверке каждого дистрибутива/оконной системы.

Имена файлов чувствительны к регистру. Дополнительный конфиг называется точно
`OpenExHIBIT.ini`. Шрифт, существующий только в Windows, нужно заменить
доступным файлом/семейством через [настройки](../CONFIGURATION.md).
Ресурсы и профиль выбираются явно и в сборку не входят.
