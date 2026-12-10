# Фон, экранное рисование и Handycam

[База опкодов](../README.md) · [Формат инструкции](../FORMAT.md)

## 4A: режимы, подготовка source, завершение

Все a0..a15 учтены существующим контрактом. Дополнения:

| Поле/ветвь | Установленный алгоритм | OpenEXhibit |
|---|---|---|
| a4 | CG loader argument/seed | отдельная загрузка с override, без загрязнения cache |
| a5,a6 | placement X/Y экранной операции | clipping без обращения за границы |
| a11,a12 | размер результата rect, отрицательный default viewport | подготовить отдельный canvas; zero в native может дать пустой результат, не считать seed/звуком обычной ветви |
| a13 lowbits | filter groups:0xCFC до crop,0x303 после crop | отдельные immutable source/result copies |
| bit1/0x400 | flipY | зеркалирование пикселей+альфы |
| bit2/0x800 | flipX | то же |
| bit4 | grayscale luma=(30R+59G+11B)/100 | RGBA alpha сохраняется |
| bit8 | sepia luma tint R250/G227/B217 | тот же integer luma, channel*gray/255 |
| 0x40 или0x100 | blur kernel5x5, центральный3x3 | нормализованный kernel; edge clamp как стабильное современное решение |
| 0x80 или0x200 | blur kernel5x5 allones | то же |
| 0x10/0x20 | поворот source при наличииrect:90CW/CCW; размер/координаты rect также поворачиваются | восстановлено из обхода source columns в draw; направление требует отдельного уточнения направления |
| a15&7 | selected BGM/ENV/loopSFX fade+stop | effect lifecycle, duration+400 у native; собственные остальные каналы не трогать |
| a15&0x4000 | message clear до/после transition | через существующий dialogue lifecycle; restore policy сверить |
| 15 int form | a14 ещё и lifecycle для неотрицательногоmode | wrapper rule (mode<0 ?0:a14) |

Flashback mode a1=-2/-3: a14 вложенный mode, a11 SFX, a3 outgoing duration,
a12 incoming duration. Вложенный529: fadeOut(duration default100) к white(-2)
илиRGB a2(-3), instant draw CG с rect/filter, fadeIn(default1200), ждать
SFXslot1 еслион!=0. Negative SFX→216. Прочие допустимые вложенные modes10..23,
26..37: direct draw, duration default500, negative SFX→26. Invalid nestedmode
no-op. a15 передаётся draw только у-3. Clear3 calls -3/529, SFX0,
a3/a12=-1, color255. Обрабатывается неблокирующей фазовой машиной, Ctrl
достигает terminal state и завершает собственное ожидание звука.

## 4B: screen destination

Отрицательное a6 выбирает основной viewport. a7..10 destination,
a11..14 source rect; -1 размеры по backing surface. Полноэкранного resize
нет: общий clip по source/destination. a15/a16 — начало raw8 mask.
Тип source из a5 bits8..11: CG/заливка/live layer; seed a4 сохраняется.
Layer destination lowflags palette/pair/tile остаётся существующим исполнителем.

Для экранной ветви используется независимый CPU canvas с публикацией в generated background. 1/255 копируют сразу,9/520 alpha,518 hard index mask с кривой a17,
геометрические modes — общий transition executor в рабочем rect. Финальный
кадр делает полную копию; alpha source учитывается при24bit blend. Исходные
GYU и resource cache не изменяются. Настоящие native physical allocations
не дублировать: сохраняем logical IDs; полная таблица cmdLid2lid должна стать
отдельным общим resolver, а не быть внедрена только в4B с поломкой остальных.

## 4C: backup и release

Original enterBackup копирует viewport surface, leaveBackup только освобождает
work/сбрасывает bookkeeping rect; не рисует исходный CG заново. Поэтому
неполноэкранный end после release нельзя превращать в полный CG.

Используется отдельный snapshot outgoing scene без textbox/модальных окон,
во время outgoing не рисовать повторно уже включённые в snapshot scene layers.
Fixed UI остаётся независимым. Не трогать logical source resources. После
incoming release сохранить финальный crop как самостоятельный displayed
background и сбросить Camera; retain0x10000 сохраняет camera/source.
То же freeze применить к outgoing-only c0<256 безplane, чтобы resetCamera
не возвращал старую картинку. Работа с цветовыми plane/SFX сохраняется.
Snapshot — проверяемая современная модель; конкурентные writes/DLT и точное
распределение слоёв native viewport остаются отдельным вопросом.

## Handycam54

CSV17. c0..3 initial rect; c4..7 valid rect; c8/9 main min/max;
c10/11 sub min/max;c12/13 duration min/max;c14 curve;c15 temporal blur;
c16flags. Bits1 mainY,2 returnInitial onexit,4 alternate sign;
8 reflect initial/valid Y,16 reflect X относительно source;
32 предпочесть текущий clip X/Y, если он внутриvalid. Уcontrol56 bits8/16/32
не повторяют преобразования54: исходный wrapper их там не применяет.

Source — принадлежащая Handycam work surface, собранная из valid area и
нормализованная к logical frame относительно initial dimensions. Поэтому
при draw56 crop нового CG должен быть приведён к прежней системе координат,
а не просто сменить sourceId под текущим source rect.

Blur — temporal history предыдущего представленного кадра, coverage c15/16;
не spatial Gaussian. Оригинал обновляет историю при изменении integer rect.
OpenEXhibit может обновлять с фиксированным временным шагом для стабильности
на разном FPS, сохраняя смысл шлейфа. RNG собственный, float interpolation,
SDL событийный цикл и smooth blend сохраняются; идентичная random trajectory
и оригинальные рывки не требуются. Резкие измененияcamera приzero time немедленные.

## Handycam55

CSV3 передаются leaveHandycam(duration,mode,extra), но все3 не читаются телом
2007. tmExit просит закончить сегмент; flags2 добавляет возврат кinitial.
Current frame должен остаться показанным после выхода, включая подменённые
пиксели56. Никакой выдуманной duration изCSV. Наша немедленная остановка без
flags2 допускается как отзывчивое управление; результат current crop сохраняется.

## Handycam56

v0 CSV19: первые17 config как54, затем duration иcurve перехода control.
v1 type0:20fields, послеtype те же19. type1:6fields:
[type=1,CGid,sourceX,sourceY,sourceW,sourceH],duration300ms фиксированwrapper.
W/H<1 берутся изновогоCG. c_draw извлекает данный source rectangle,
растягивает нацелую work surface, blended replacement300ms; не оставляет
необновлённый «остаток исходного source». Повторная56 берёт текущий blend как
outgoing, безскачка кпрошлой картинке. Geometric state/RNG не перезапускаются.

## Современная плавность

OpenEXhibit сохраняет конечный результат, используя непрерывную интерполяцию:
9/dissolve и Handycam replacement используют непрерывный progress вместо16
скачков coverage. Начало/конец и коэффициент скорости value сохраняются;
При modern-rule=0 raw8 mask использует жёсткий порог; modern-rule=1 включает плавное раскрытие.
Камера рисуется через float UV(SDL_RenderGeometry) с linear sampling, CPU
history использует float crop. Temporal blur нормализуется по прошедшему
времени относительно60Hz, чтобы след не менял длину при изменении FPS.
Это намеренные отличия OpenEXhibit, не заявления о pixel-perfect original.

## Реализованный объём и оставшиеся границы

4A: seed override, staged filters (flip/grayscale/sepia/3x3/5x5), поворот rect
CW/CCW, result size/placement, preserve clip, flashback529 и direct variants,
selected audio lifecycle. 4B: screen canvas copy/mask/dissolve/геометрия с clip,
mask origins, без изменения прежнего indexed layer executor. 4C: outgoing picture
capture безfixed UI/textbox, подавление повторного scene render и freeze конечного
crop приrelease. Handycam: owned source crop replacement, repeated blend interruption,
bit32, temporal history, smooth UV, freeze modified pixels на55. В QFX10 / Enhanced FXS1 фазы Handycam history и Weather сохраняются;
блокирующие 4A/4B/4C остаются запрещены. См. текущий контракт.

Остаются: физические aliases/несуществующие UI/character surface destinations4B,
полныйнабор0x212/0x213, precise palette/paired-alpha и surface flags,
nativeHQ kernel border rules, dynamic writes вsnapshot 4C, overlay ownership
внепринятого профиля scene IDs>=100. Отдельный вопрос: retained clip сresult
неравнымviewport и post-filter внепервогоrect. Случаи не объявлены готовыми.
Преобразованные экраны/Handycam используют existing generated Still IDs:
Quick сохраняет pixels, Native может отказать; это явно ограниченная совместимость.
