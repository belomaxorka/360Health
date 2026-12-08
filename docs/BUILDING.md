# Building 360Health

## 1. Toolchain

| Component | Version | Notes |
|---|---|---|
| Windows | 7 – 11 | VS2010 installs fine on Windows 10/11 |
| Visual Studio | **2010** (Professional/Ultimate) + **SP1** | Express editions do not load XDK platforms |
| Xbox 360 SDK (XDK) | 2.0.21256.x (recommended) or 2.0.21076.x | Proprietary — obtain it yourself, never commit it |

Install order: Visual Studio 2010 → VS2010 SP1 → XDK. After installing the XDK, VS2010 shows a
new platform **Xbox 360** and the environment variable `XEDK` points to the SDK
(e.g. `C:\Program Files (x86)\Microsoft Xbox 360 SDK`).

Check: `echo %XEDK%` prints the SDK path, and `%XEDK%\lib\xbox\xboxkrnl.lib` exists.

## 2. Build

1. Open `probe\probe.sln` in VS2010.
2. Configuration **Release**, platform **Xbox 360**.
3. Build → `probe\Release\probe.xex`.

## 3. Run on the console

### Option A — FTP (Aurora / XeXMenu / DashLaunch)
1. Upload `probe.xex` to e.g. `Hdd1:\Apps\360Health\`.
2. Launch it from Aurora's file manager.
3. When it returns to the dashboard, download `Hdd1:\Apps\360Health\probe.log`.

### Option B — XBDM (DevGL / devkit, recommended for development)
DevGL consoles run the debug monitor `xbdm`, so the PC tools from the XDK work:
1. Find the console's IP (Aurora shows it, or your router).
2. **Xbox 360 Neighborhood** → *Add Xbox 360* → enter the IP. Set it as default console.
3. In VS2010: project properties → *Console Deployment* → deploy to `devkit:\360Health`; F5 deploys and runs.
4. **xbWatson** shows `OutputDebugString` output live — the probe prints everything there too.

If Neighborhood can't see the console, check that `xbdm.xex` is loaded (DashLaunch/DevGL
plugin config) and that the PC and console are in the same subnet.

## 4. Kernel reverse engineering (research phase)

- **Ghidra** (free) + the **XEXLoaderWV** loader, or IDA Pro with an XEX loader.
- Kernel image: dump `xboxkrnl.exe` from your console's NAND / from the XDK's
  recovery files. **Do not commit kernel binaries or databases** (they are copyrighted;
  `.gitignore` already excludes them).
- Note the exact kernel version (`probe.log` prints it) — offsets differ between versions.
