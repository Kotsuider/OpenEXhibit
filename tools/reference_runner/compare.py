"""Offline comparison of event captures. Never starts a game."""
import argparse
from difflib import SequenceMatcher
import json
from pathlib import Path

import numpy as np
from PIL import Image

from media import parallel


def read(path):
    return json.loads((path / "events.json").read_text("utf8"))


def pixels(path, key):
    with Image.open(path / (key + ".png")) as image:
        return np.asarray(image.convert("RGB").resize((800, 600)), dtype=np.int16)


def metrics(delta, box):
    x, y, r, b = box
    area = delta[y:b, x:r]
    # Local maxima keep small displaced items visible against large flat areas.
    tiles = np.pad(area, ((0, -area.shape[0] % 16), (0, -area.shape[1] % 16)))
    peak = tiles.reshape(tiles.shape[0]//16, 16, -1, 16).mean((1, 3)).max()
    return dict(mean=round(float(area.mean()), 4), peak=round(float(peak), 4))


def compare(original, other, repeat, output, video=True):
    runs = [read(path) for path in (original, other, repeat)]
    if len({r["data"] for r in runs}) != 1 or len({r["scenario"] for r in runs}) != 1:
        raise ValueError("Different resources or routes")
    if runs[0]["engine"] != runs[2]["engine"] or original.resolve() == repeat.resolve():
        raise ValueError("Need an independent repeat of the reference engine")
    output.mkdir(parents=True)
    ids = [[e["id"] for e in r["events"]] for r in runs]
    expected = runs[0]["expected"]
    report = dict(sequence={}, image={}, response={}, timers="Отдельная проверка не проводилась",
                  capture=[r.get("error") for r in runs],
                  gaps_ms=[r.get("capture_gaps_ms", []) for r in runs],
                  runs=[str(p) for p in (original, other, repeat)])
    lines = ["# Сравнение Clear", "", "## Последовательность"]
    for name, route, run in zip(("A", "B", "A2"), ids, runs):
        issues = [dict(kind=op, expected=expected[i:j], observed=route[k:l])
                  for op, i, j, k, l in SequenceMatcher(None, expected, route).get_opcodes()
                  if op != "equal"]
        report["sequence"][name] = issues
        lines.append(f"- {name} — " + (str(issues) if issues else "порядок совпал"))
    lines += ["", "## Кадры", "", "| Событие | Область | Среднее | Пик 16×16 | Пик повтора |",
              "|---|---|---:|---:|---:|"]
    for key in expected:
        if any(route.count(key) != 1 for route in ids):
            continue
        a, b, c = [pixels(path, key) for path in (original, other, repeat)]
        diff, noise = [np.abs(a-x).max(axis=2) for x in (b, c)]
        Image.fromarray(np.minimum(diff*4, 255).astype("uint8")).save(output / (key + "-diff.png"))
        Image.fromarray(np.hstack([a, b]).astype("uint8")).save(output / (key + "-pair.png"))
        detail = report["image"][key] = {}
        for region, box in runs[0]["regions"][key].items():
            result, baseline = metrics(diff, box), metrics(noise, box)
            flagged = any(result[k] > baseline[k] for k in result)
            detail[region] = dict(result=result, repeat=baseline, review=flagged)
            lines.append(f"| {key} | {region} | {result['mean']} | {result['peak']} | "
                         f"{baseline['peak']} {'⚠' if flagged else ''} |")
    lines += ["", "⚠ Разница выше разброса повтора. Нужна проверка.", "",
              "## Отклик", "", "Миллисекунды от ввода до первого изменения области захвата. "
              "Время ожидания не участвует в оценке изображения."]
    for name, run in zip(("A", "B", "A2"), runs):
        times = {e["id"]: e.get("response_ms") for e in run["events"]}
        report["response"][name] = times
        lines.append(f"- {name} — " + ", ".join(f"{k} {v}" for k, v in times.items() if v is not None))
    lines += ["", "## Таймеры", report["timers"], "", "## Захват"]
    lines.extend(f"- {name} — {error or 'без зарегистрированных ошибок'}"
                 for name, error in zip(("A", "B", "A2"), report["capture"]))
    for name, gaps in zip(("A", "B", "A2"), report["gaps_ms"]):
        if gaps:
            lines.append(f"- {name} — интервалы без новых кадров дольше 500 мс "
                         + ", ".join(f"{a}–{b}" for a, b in gaps) + " мс. "
                         "Видео удерживает предыдущий кадр. Отклик внутри интервала не подтверждён.")
    (output / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), "utf8")
    (output / "report.ru.md").write_text("\n".join(lines), "utf8")
    if video and ids[0] == ids[1] == expected and not any(report["capture"]):
        parallel(*[(path / (run["engine"] + ".mp4"), run["events"])
                   for path, run in zip((original, other), runs)], output / "comparison.mp4")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("original", "other", "repeat", "output"):
        parser.add_argument(key, type=Path)
    compare(**vars(parser.parse_args()))
