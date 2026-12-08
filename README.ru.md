# 360Health

**Монитор состояния накопителя и консоли для прошитых Xbox 360 (RGH / JTAG / DevGL).**

[![Platform](https://img.shields.io/badge/platform-Xbox%20360-107C10)](#)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Build](https://github.com/belomaxorka/360Health/actions/workflows/build.yml/badge.svg)](https://github.com/belomaxorka/360Health/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/belomaxorka/360Health?include_prereleases)](https://github.com/belomaxorka/360Health/releases)

[English version](README.md)

360Health — homebrew-приложение для Xbox 360. Оно читает S.M.A.R.T. внутреннего накопителя и
датчики самой консоли, оценивает их цветом (зелёный / жёлтый / красный) и показывает всё на одном экране с живыми
температурами. На диск приложение ничего не пишет.

![Вкладка HDD](.github/screenshots/hdd.png)

| Thermals | System |
|---|---|
| ![Вкладка Thermals](.github/screenshots/thermals.png) | ![Вкладка System](.github/screenshots/system.png) |

## Возможности

- **Здоровье диска.** Модель, прошивка, объём, наработка и полная таблица S.M.A.R.T. с порогами, с оценкой по
  правилам CrystalDiskInfo, рядом — собственный вердикт диска (SMART RETURN STATUS). Переназначенные, ожидающие и
  неисправимые секторы выводятся отдельно.
- **HDD или SSD.** Тип накопителя определяется сам (SSD с TRIM или HDD с оборотами). Для SSD —
  **израсходованный ресурс** и **объём записи** из журнала ATA Device Statistics, а если его нет — по атрибутам
  производителя (с пометкой «приблизительно»). Ресурс SSD входит в оценку.
- **Температуры.** CPU, GPU, EDRAM и плата раз в секунду, минимум / максимум за сеанс, график за минуту и оценка по
  каждому датчику.
- **Система.** Ревизия материнской платы (от Xenon до Winchester) и тип загрузочной флеш-памяти (NAND или eMMC),
  версии ядра и SMC, причина включения, лоток, AV-кабель и положение консоли.
- **Загрузочный образ.** Каким способом консоль запускает неподписанный код — по сборке загрузчика (CB), так же, как
  это делает DashLaunch: JTAG, Glitch (RGH1), Glitch2 (RGH1.2, RGH2) или Glitch2m (devkit-CB), а также RGH3, которого
  DashLaunch не знает (его CB_B — собственный загрузчик RGH3), плюс сам номер сборки CB; и версия DashLaunch, если он
  загружен. RGH1.2 и RGH2 так не различить: они отличаются чипом и образом SMC, а не CB.
- **DVD-привод.** Модель и версия прошивки, как их сообщает сам привод (например, Lite-On DG-16D5S, 1175).
  Кастомную прошивку привода (iXtreme, LT+) приложение не определяет: она выдаёт себя за
  стоковую, и командами только на чтение их не отличить.
- **Отчёт.** Одна кнопка сохраняет текстовый отчёт рядом с приложением, со скрытым серийником — его удобно приложить
  к сообщению на форуме или к issue.
- **SD и HD.** HDMI и VGA в 720p / 1080p, на экранах 4:3 — с полосами, а для композита 640x480 — компактная
  раскладка в безопасной зоне телевизора.
- **Только чтение.** См. [Безопасность](#безопасность).

<img src=".github/screenshots/compact.png" alt="Компактная раскладка на композитном выходе" width="480">

*Компактная раскладка на композитном выходе (640x480).*

## Требования

- Xbox 360, запускающий неподписанный код: RGH, JTAG или DevGL.
- Дашборд 2.0.17559 (последний).
- Способ скопировать файлы на консоль и запустить `.xex`, например Aurora с её FTP-сервером.

## Установка и запуск

1. Скачать `360Health.xex` из [Releases](https://github.com/belomaxorka/360Health/releases).
2. Скопировать его в папку на консоли, например `Hdd1:\Apps\360Health\`.
3. Запустить из Aurora (или любого файлового менеджера, умеющего запускать `.xex`).

| Кнопка | Действие |
|---|---|
| **LB / RB** или D-pad ← / → | Переключить вкладку |
| D-pad ↑ / ↓ | Прокрутить таблицу SMART |
| **X** | Сохранить отчёт `360Health-ГГГГММДД-ЧЧММСС.txt` рядом с `.xex` |
| **B** или **Back** | Выход |

Если запуск завис или упал, следующий скажет об этом, а раздел **[Diagnostics]** отчёта назовёт шаг, на котором он
остановился. Чтобы получить лог, положите рядом с `.xex` пустой `debug.txt`: следующий запуск запишет
`360Health.log`. В логах и отчётах серийник и WWN диска скрыты.

## Совместимость

360Health проверен и работает на RGH и DevGL с последним дашбордом, с заводским жёстким диском и с SATA SSD, на
прогрессивных выходах HDMI / VGA и на композитном SD, на экранах 4:3 и 16:9.

Запускали на другой конфигурации (JTAG, старый дашборд, другой диск или выход)?
[Расскажите в issue](../../issues/new?template=bug-report.md) — работает оно или нет.

## Безопасность

В диск отправляются **только команды чтения**. В ATA-слое зашит белый список (`IDENTIFY DEVICE`,
`SMART READ DATA`, `SMART READ THRESHOLDS`, `SMART RETURN STATUS`, а `SMART READ LOG` — только для каталога журналов
и журнала Device Statistics); всё остальное отклоняется до вызова ядра, а тесты проверяют по этому списку каждую
возможную команду. Команды SMC так же ограничены чтением. Security-сектор диска не трогается. DVD-приводу уходит
одна команда, ATA `IDENTIFY PACKET DEVICE`, и больше ничего: ни SCSI, ни vendor-команд, ни команд разблокировки и
работы с ключом; серийник привода нигде не показывается. Загрузочная флеш-память открывается только на чтение, и из
неё читаются лишь три открытых заголовка, каждый через свой список: заголовок флеша и два 16-байтных заголовка
загрузчиков. Ни keyvault, ни образ SMC, ни ключи не читаются; вызовов гипервизора нет.

## Сборка

360Health собирается открытым тулчейном [xsdk](https://github.com/xenosworks/xsdk) в Linux или WSL (Debian).
Microsoft XDK не нужен.

```bash
# Один раз: пакеты, xsdk и его GCC (~10-20 мин)
sudo apt install -y build-essential bison flex texinfo libgmp-dev libmpfr-dev libmpc-dev \
  curl xz-utils patch python3 cmake ninja-build git
git clone https://github.com/xenosworks/xsdk.git ~/xsdk && cd ~/xsdk
PREFIX=$HOME/xsdk-gcc WORK=$HOME/xsdk-gcc-work JOBS=$(nproc) bash tools/toolchain/build.sh
make -j$(nproc)

# 360Health -> src/build/360Health.xex
cmake -S src -B src/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$HOME/xsdk/cmake/xsdk.cmake \
  -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build src/build
```

Опции: `-DHEALTH_DEBUG_LOG=ON` — лог всегда, с hex-дампами (`360Health-debug.xex` в релизе);
`-DHEALTH_SCREENSHOT=ON` — **Y** сохраняет экран в BMP, серийник показан скрытым.

Тесты на ПК (обычный gcc, без xsdk и консоли) проверяют разбор и оценки, белые списки команд, раскладку экрана во
всех поддерживаемых разрешениях и текстовый отчёт:

```bash
cmake -S tests -B tests/build && cmake --build tests/build && ctest --test-dir tests/build --output-on-failure
```

История изменений — в [CHANGELOG](CHANGELOG.md).

## Благодарности

- [xenosworks/xsdk](https://github.com/xenosworks/xsdk) — открытый SDK и тулчейн, которым собирается 360Health
- [Документация SMC на Free60](https://free60.org/Hardware/Console/SMC/)
- [landaire/LaunchCode](https://github.com/landaire/LaunchCode) — пример работы с SMC
- [jogolden/testdev](https://github.com/jogolden/testdev) — прототипы экспортов ядра
- [Xenia](https://github.com/xenia-project/xenia) — ординалы экспортов ядра

Идею 360Health подсказал проект [PS3 Health](https://github.com/lucasdaddiego/ps3-health).

## Лицензия

[MIT](LICENSE)
