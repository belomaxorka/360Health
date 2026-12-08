# Building 360Health

360Health is built with [xsdk](https://github.com/xenosworks/xsdk), an open-source (MIT) SDK and GCC
toolchain for Xbox 360 titles on the retail kernel. **No Microsoft XDK and no Visual Studio are needed.**

## 1. WSL and Debian (Windows 10/11)

In an **administrator** terminal:

```powershell
wsl --install -d Debian
```

Reboot if asked, then create the Linux user in the Debian window.

> If `wsl --install` fails with `Error: 50` / `WSL_E_INSTALL_COMPONENT_FAILED` and `dism.log` says
> *"Parent features must be enabled"*, Windows has a pending update: restart (Start → Restart, not
> Shut down) and run the command again.

## 2. Packages

In Debian:

```bash
sudo apt update && sudo apt install -y build-essential bison flex texinfo libgmp-dev libmpfr-dev \
  libmpc-dev curl xz-utils patch python3 cmake ninja-build git
```

## 3. xsdk and its toolchain (once, ~10–20 min)

```bash
git clone https://github.com/xenosworks/xsdk.git ~/xsdk
cd ~/xsdk
PREFIX=$HOME/xsdk-gcc WORK=$HOME/xsdk-gcc-work JOBS=$(nproc) bash tools/toolchain/build.sh
make -j$(nproc)
```

The script downloads GCC, binutils and newlib from ftp.gnu.org / sourceware.org and checks their SHA-256.
`make` builds `libxsdk.a`, which titles link.

## 4. Build 360Health

From the 360Health checkout (inside WSL, Windows drives are under `/mnt/c/...`):

```bash
cd probe
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$HOME/xsdk/cmake/xsdk.cmake \
  -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

Result: `probe/build/360Health.xex`. (The source folder keeps its research-era name, `probe/`.)

## 5. Run on the console

The console must launch unsigned `.xex` files (RGH/JTAG/DevGL with Aurora, FSD or XeXMenu) and serve FTP.

1. Upload over FTP, e.g. to `Hdd1:\Apps\360Health\`:
   ```powershell
   curl.exe -T probe\build\360Health.xex "ftp://<console-ip>/Hdd1/Apps/360Health/" --user <ftp-user>
   ```
   (`curl` asks for the password; your FTP client works just as well.)
2. Launch `360Health.xex` from Aurora's file browser. **LB/RB** switch tabs, **X** saves a report, **B** exits.
3. Once you have exited (FTP is down while a title runs), download the log and any `360Health-*.txt` report beside it:
   ```powershell
   curl.exe "ftp://<console-ip>/Hdd1/Apps/360Health/360Health.log" --user <ftp-user> -o 360Health.log
   ```

If the console hangs, power it off and fetch `360Health.log` anyway: every line is written as it happens, so the
last line names the step that hung.

## 6. Kernel reverse engineering (optional, research)

Ghidra with the XEXLoaderWV loader opens `xboxkrnl.exe` dumped from your own console. Never commit kernel
binaries or databases (`.gitignore` excludes them).

## 7. Testing

The parsing, grading, report and screen layout are tested on a PC: plain gcc and CMake, no xsdk and no console. In
WSL (or any Linux with `build-essential`, `cmake` and `python3`), from the checkout:

```bash
cmake -S tests -B tests/build
cmake --build tests/build
ctest --test-dir tests/build --output-on-failure
```

| Test | What it checks |
|---|---|
| `parse` | IDENTIFY, SMART data / thresholds and the Device Statistics log, from both test consoles' dumps (`tests/fixtures/`), with the values runs 7-9 recorded; synthetic edge cases: thresholds, sector counters, packed temperatures, Device Statistics flags and pages, wear and written fallbacks, temperature grades, the masked serial |
| `whitelist` | All 256 x 256 x 256 ATA command / feature / log address combinations and all 256 SMC commands against the read-only lists, and the 8-page limit |
| `serial` | Every fixture's IDENTIFY has the serial (words 10-19) and WWN (108-111) zeroed |
| `layout` | `probe/ui.c`, both layouts, every tab, at 1280x720, 1920x1080, 640x480, 720x480 and 720x576: every glyph inside the frame (compact: the title-safe area), no overlapping text, under 3072 glyphs a frame |
| `report` | The X report for each case against `tests/golden/*.txt`, the serial masked |
| `serial_logs` | Only where `logs/` exists: no fixture or golden file holds a serial those logs reveal |

The tests build with `-Wall -Wextra -Werror` and AddressSanitizer / UndefinedBehaviorSanitizer
(`-DHEALTH_TESTS_SANITIZE=OFF` turns those off).

- **A report change on purpose**: `UPDATE_GOLDEN=1 tests/build/test_report` rewrites `tests/golden/`; review the diff
  before committing it.
- **New fixtures** from a debug-build log (`360Health-debug.xex`): put the log in `logs/`, name it in
  `tests/tools/extract_fixtures.py`, and run the script. It zeroes the serial and WWN, recomputes the IDENTIFY
  checksum, and fails if any serial from `logs/` is left in `tests/`.
- **A layout problem**: `LAYOUT_DUMP=1 tests/build/test_layout` lists every draw of each failing frame.

What only a console run tests: the kernel calls (the ATA pass-through, the SMC, the display), and how the screen
really looks.
