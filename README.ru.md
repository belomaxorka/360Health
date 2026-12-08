# 360Health

**Монитор S.M.A.R.T. жёсткого диска и состояния железа для прошитых Xbox 360 (RGH / JTAG / DevGL).**

[English version](README.md)

360Health — homebrew-приложение (`.xex`) для Xbox 360, аналог *PS3 Health*. Показывает:

- температуры CPU / GPU / EDRAM / платы (через SMC);
- версию SMC, положение консоли, состояние лотка, тип AV-кабеля, причину включения;
- версию ядра;
- модель, серийник, прошивку и **S.M.A.R.T.** жёсткого диска *(в исследовании)*;
- модель и прошивку DVD-привода *(в планах)*.

> ⚠️ **Статус: исследование.** Зонд [`probe`](probe/) уже читает S.M.A.R.T. на RGH с retail-ядром через
> `IOCTL_IDE_PASS_THROUGH`; дальше — полноценное приложение. Подробности — [docs/research.md](docs/research.md).
> Готовые сборки — в [Releases](https://github.com/belomaxorka/360Health/releases), история — в [CHANGELOG](CHANGELOG.md).

## Безопасность

В диск отправляются **только команды чтения** (`IDENTIFY DEVICE`, `SMART READ DATA`,
`SMART READ THRESHOLDS`, `SMART RETURN STATUS`). Всё остальное блокируется в коде до вызова ядра.
Security-сектор диска не трогается.

## Совместимость

| Прошивка | Дашборд | HDD | Статус |
|---|---|---|---|
| RGH | 17559 (Metro) | Заводской 500 ГБ (Seagate ST500LM012) | ✅ работает (зонд 0.2.0+) |
| DevGL (Zero Fuses) | 17559 (Metro) | — | ⏳ после RGH |
| JTAG | любой | любой | ❔ не тестировалось |
| любая | NXE / Blades (до Metro) | любой | ❔ не тестировалось — внутренности ядра могут отличаться |
| любая | любой | Сторонний диск / USB | ❔ не тестировалось |

## Сборка

Windows с WSL (Debian) или Linux и открытый тулчейн [xsdk](https://github.com/xenosworks/xsdk) — XDK не нужен.
См. [docs/BUILDING.md](docs/BUILDING.md).

## Запуск зонда

1. Скопировать `probe.xex` на консоль (например, по FTP из Aurora).
2. Запустить — рядом появится `probe.log`, на экране будет сводка; **Back** — выход.
3. Забрать `probe.log` по FTP и приложить к issue.

## Лицензия

[MIT](LICENSE)
