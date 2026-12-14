# Определения экрана настроек

[База опкодов](../README.md) · [Формат инструкции](../FORMAT.md)

## Пять секций CSV

Секции отделены `;`, поля внутри — `,`. Пустые поля сохраняются.

| Секция | Поля Clear | Содержимое |
|---|---:|---|
| Заголовок | 22 | Четыре layer ID, число страниц, side image/XY, labels/XY, tab image/XY/deltaXY, exit image/XY, main image/XY |
| Эффекты | 147, прежний вариант 144 | Page image/XY, 9 radio по 3 поля, 6 optional toggle по 4, 6 slider по 15, в новом варианте fullscreen image/XY |
| Сообщения | 42 | Page image/XY, 3 radio по 3, 2 slider по 15 |
| Звук | 438 | Page image/XY, 15 групп по 29; неиспользуемая группа начинается с -1 |
| Видео | 36 | Page image/XY, toggle по 3, 2 slider по 15 |

Slider, 15 полей:
`width,height,bar,barX,barY,pin,pinX,pinY,travel,deltaX,deltaY,property,min,max,step`.

Sound group, 29 полей:
`playback image/XY, enable image/XY, slider (15), sample-label image/XY,
sample ID, character ID, sample text XY, optional dot-separated character IDs`.

Порядок playback/enable принципиален: это разные действия. Первая картинка — нота,
вторая — галочка разрешения звука. Синий playback не записывается в постоянный mute.

## Координаты и состояния

- Side XY задаётся абсолютно; labels, tabs и EXIT — относительно side.
- Main XY задаётся абсолютно; page artwork — относительно main.
- Ползунки и звуковые контролы используют XY слоя page; в Clear page имеет смещение Y=8.
- Radio/обычные toggle страницы эффектов, сообщений, видео используют main.
- Hitbox следует тому же прямоугольнику, что отрисовка.

Tab и EXIT подписи уже нарисованы в labels image. Японские надписи не генерируются
в C++. Toggle strip: 6 кадров; sound playback/enable: 4; sample label: 3.
Slider: четыре вертикальных кадра blue/white и pressed blue/white.
Белый цвет заполнения и рамок нельзя вырезать универсальным colorkey.
Подсветка разделов получает маску side image без повторного покрытия под ней.

## Системные регистры

S — оригинальные системные регистры; в текущем GameState API они называются getR/setR.
Они не совпадают с сюжетными R/T интерпретатора.

| Элемент | Привязка |
|---|---|
| Три группы режимов GUI | S[S15 + 0..2], варианты сверху вниз 2/1/0 |
| Local flags | S[S15 + 4] |
| Skip unread, параметр 120 | S10 bits4..7: 0 — read-only skip, 0x10 — разрешить unread |
| Параметры local flag | 126→bit0, 127→bit2, 129→bit3, 130→bit4 |
| Compact wheel history / high-quality resize | bit2 / bit3 local flags |
| Базовые времена эффектов | S17..S22 |
| Auto minimum / character wait | S13 / S12; оба относятся к Auto |
| Music mute / volume | S31 / S32 |
| Environment mute / volume | S34 / S35 |
| Effect mute / volume | S37 / S38 |
| Общие voice mute / volume при S30=0 | S40 / S41 |
| Индивидуальные voice mute / volume при S30!=0 | S[43+2*id] / S[44+2*id] |
| Movie audio flag | S23 bit0 |
| Movie quality / volume | S24 bits12..15, обратный slider 7-value / bits0..11 |
| Последний обычный слот | S5, не относится к настройкам громкости |

Звук использует шкалу ExHIBIT 0..256. Общая и сценарная громкость умножаются;
SDL получает линейно переведённое значение 0..128.

OpenEXhibit сохраняет флаг компактной истории в оригинальном профиле. Колесо
листит реплики в окне диалога независимо от значения флага, а при открытом
логе прокручивает лог. При увеличении логического кадра на Android применяется
линейная фильтрация текстур.

## Нота и mute

Первый клик ноты включает пробу, повторный — останавливает. Для music/env/effect
используется цикл. Голос играет один: другая проба заменяет предыдущую, окончание
снимает синее состояние. Выключенная категория не запускает пробу.
При закрытии Config пробы останавливаются; заменённая музыка возвращается
с начала, без восстановления позиции аудиопотока.

Функции оригинала в config event loop: playMusic/stopMusic, playEnv/stopEnv,
playLoopEffect/stopLoopEffect, testVoice/stopVoice. Mute обрабатывается отдельно.

## Где хранятся значения

| Файл | Роль |
|---|---|
| ExHIBIT.ini | Структурная конфигурация проекта: CLASS, USER_FOLDER, CHARACTERS, N_REG/N_STRREG, N_MESSAGE/N_LOCREG и т.д. |
| USER_FOLDER/CLASS.system.dat | FCReg системных настроек, прогресса и карты прочитанности |
| USER_FOLDER/config.rnf | В оригинальном файле fq/refq/sx/sy; точный протокол ещё не установлен |
| OpenExHIBIT.ini | Расширения нашего интерпретатора: overlays, шрифты, save_mode |

Config сохраняет только затронутые поля CLASS.system.dat, сохраняя остальные байты,
соседние биты и исходный размер массива. Используется commitSaveIndex с backup
и атомарной заменой. Повреждённый файл не заменяется как пустой; отсутствующий
может быть создан из текущих системных регистров. Чтение проверяет FCReg/NUL,
длину и число регистров до применения, чтобы не оставить частично загруженное состояние.

При запуске применяются известные mute/volume. Quick/native/enhanced загрузка
не откатывает системные настройки и прочитанность вместе с сюжетным снимком.
config.rnf нашей версией пока не перезаписывается: fq/refq не интерпретируются догадками.
