# 构建与测试 / Build and test

## 开发环境 / Requirements

Windows 11 x64 · Visual Studio 2022 (Desktop development with C++, Windows SDK) · CMake 3.24+ · PowerShell 7 · Python 3

从项目根目录运行以下命令。安装包另需 Inno Setup 6，可将 ISCC.exe 加入 PATH。
Run these commands from the repository root. Packaging also requires Inno Setup 6 with ISCC.exe on PATH.

```powershell
cmake -S . -B work/full -G "Visual Studio 17 2022" -A x64
cmake --build work/full --config Release --parallel 4
ctest --test-dir work/full -C Release --output-on-failure
```

| 路径 / Path | 用途 / Purpose |
| --- | --- |
| `src/playback` | 媒体会话和播放进度 / Media session and playback position |
| `src/lyrics` | 读取面板、定位歌词、估算尾段 / Panel reader, line selection and outro estimates |
| `src/overlay` | 绘制和鼠标穿透 / Rendering and pointer input |
| `src/app` | 浮窗、设置和登录监听 / Overlay, settings and sign-in watcher |

## 可选检查 / Optional checks

桌面测试使用演示窗口，会将演示窗口移到鼠标下并打开设置。运行时请保持鼠标静止。真实播放测量工具 `tools/MeasureNative.ps1` 另需明确指定 `-ControlPlayback`，会控制播放器、进度和窗口，未包含在下列命令中。

The desktop smoke test positions a demo window under the pointer and opens its settings. Keep the pointer still. The separate `tools/MeasureNative.ps1` tool controls live playback, seeking and window state. It requires explicit opt-in via `-ControlPlayback` and is excluded below.

```powershell
cmake --build work/full --config Release --target RenderSmoke SettingsSmoke NativeProbe
pwsh -NoProfile -File tests/DesktopSmoke.ps1
```

## 打包 / Packaging

```powershell
ISCC.exe installer/AppleMusicLyrics.iss
Get-FileHash outputs/AppleMusicLyrics-Setup-0.2.2-x64.exe -Algorithm SHA256
```

安装包包含浮窗、监听程序和许可证。测试与测量工具仅供开发使用。
The installer includes the overlay, watcher and license. Test and measurement tools are development-only.

## 换行测量 / Line timing

早期核心版，单机五首歌。原生高亮出现后 0–300 毫秒内显示正确行算通过，提前、超时、错行或漏行算失败。缺少可靠参照的事件另列。

These figures come from an earlier core build on one PC with five songs. A pass requires the correct line within 0–300 ms after the native highlight. Early, late, incorrect and missed lines fail. Events without a reliable reference are listed separately.

| 窗口 / Window | 通过 / Scored | 比例 / Rate | 缺参照 / Unscored |
| --- | ---: | ---: | ---: |
| 普通 / Normal | 46 / 50 | 92.00% | 11 |
| 最小化 / Minimized | 40 / 45 | 88.89% | 16 |
| 还原后 / Restored | 45 / 49 | 91.84% | 12 |
| 总计 / Total | 131 / 144 | 90.97% | 39 |

v0.2.2 未重测此指标。尾段估算不能作为原生高亮参照。目标是每组至少五首歌、50 次有效换行、无缺失参照，分别达到 95%。

This benchmark has not been repeated on v0.2.2. Estimated outro lines cannot serve as native references. The goal is 95% in each window state with at least five songs, 50 scored transitions and no missing references per group.
