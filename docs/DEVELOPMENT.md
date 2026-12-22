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
| `src/lyrics` | 读取面板、定位歌词、全曲时间轴 / Panel reader, line selection and full-track timing |
| `src/overlay` | 绘制和鼠标穿透 / Rendering and pointer input |
| `src/app` | 浮窗、设置和登录监听 / Overlay, settings and sign-in watcher |

## 可选检查 / Optional checks

桌面测试使用演示窗口，会将演示窗口移到鼠标下并打开设置。运行时请保持鼠标静止。真实播放测量工具 `tools/MeasureNative.ps1` 另需明确指定 `-ControlPlayback`，会控制播放器、进度和窗口，未包含在下列命令中。

The desktop smoke test positions a demo window under the pointer and opens its settings. Keep the pointer still. The separate `tools/MeasureNative.ps1` tool controls live playback, seeking and window state. It requires explicit opt-in via `-ControlPlayback` and is excluded below.

```powershell
cmake --build work/full --config Release --target RenderSmoke RenderChecks SettingsSmoke NativeProbe
pwsh -NoProfile -File tests/DesktopSmoke.ps1
```

## 验证时间轴 / Verify timing sources

CTest 中的同步用例不需要网络或真实播放。可选运行 `work/full/Release/SyncTests.exe PublicExample` 请求 LRCLIB 文档里的公开样曲，只验证联网解析。该检查不会读取播放器或测量听感。

The synchronization tests run offline. The optional `work/full/Release/SyncTests.exe PublicExample` checks a public LRCLIB fixture. It does not read playback or measure accuracy.

- 直接匹配需曲名、艺人、可用的专辑、时长和原生行序吻合。无可用结果时可用曲名再次查询。备用候选须至少匹配 8 行和 90% 的行序，并取得 3 个稳定的换行偏移样本。切歌后丢弃旧请求。程序运行时无需图像捕获。
- Direct matches check title, artist, available album, duration and native line order. A fallback title search requires at least 8 matched lines, 90% coverage and three consistent transition offsets. Track changes discard stale responses. Image capture is confined to development tools.

## 打包 / Packaging

```powershell
ISCC.exe installer/AppleMusicLyrics.iss
Get-FileHash outputs/AppleMusicLyrics-Setup-0.4.4-x64.exe -Algorithm SHA256
```

安装包包含浮窗、监听程序和许可证。测试与测量工具仅供开发使用。
The installer includes the overlay, watcher and license. Test and measurement tools are development-only.

## 换行测量 / Line timing

`--probe` 使用本机已保存的时间轴开关和授权。启用 LRCLIB 时，实测和正式运行一样可能发起联网查询。数值日志末两列为当前显示来源和自动校准毫秒数。来源 0 表示没有时间轴参与当前显示，2 为 LRCLIB，3 为本地文件，8 为 Apple 本机时间轴。

`--probe` uses saved consent and timing settings, including network requests if LRCLIB is enabled. The two trailing numeric columns record the displayed timing source (0 for no timeline, 2 for LRCLIB, 3 for a local file, 8 for Apple timing) and automatic correction in milliseconds.

v0.4.2 在 Apple 时间轴匹配后和跳转后，仅在换行附近采样，每轮最多 90 秒、320 次。整体校正需要至少 3 次相邻换行的偏差跨度不超过 180 毫秒。窗口状态变化时保留本曲有效样本。一次同曲对照按进度条读数对齐两次播放，4 次可比换行的最小化与展开差值为 +8、+40、−44、−31 毫秒。另一次原生高亮在两种状态下都未匹配到浮窗行。该小样本只用于检查窗口状态差异。下表描述早期版本。

In v0.4.2, a successful Apple match or a seek starts a calibration period limited to 90 seconds and 320 reads near line changes. A global correction requires three adjacent transitions with offsets spanning at most 180 ms. Window state changes preserve valid samples for the track. One paired playback check aligned by scrubber ticks yielded minimized minus visible differences of +8, +40, −44 and −31 ms. One other native highlight had no matching overlay row in either state. This small sample only checks window parity. The table below covers an earlier build.

早期核心版，单机五首歌。原生高亮出现后 0–300 毫秒内显示正确行算通过，提前、超时、错行或漏行算失败。缺少可靠参照的事件另列。

These figures come from an earlier core build on one PC with five songs. A pass requires the correct line within 0–300 ms after the native highlight. Early, late, incorrect and missed lines fail. Events without a reliable reference are listed separately.

| 窗口 / Window | 通过 / Scored | 比例 / Rate | 缺参照 / Unscored |
| --- | ---: | ---: | ---: |
| 普通 / Normal | 46 / 50 | 92.00% | 11 |
| 最小化 / Minimized | 40 / 45 | 88.89% | 16 |
| 还原后 / Restored | 45 / 49 | 91.84% | 12 |
| 总计 / Total | 131 / 144 | 90.97% | 39 |

v0.4.0 未重测此指标。最小化状态的参考时间由其他两次可见窗口的回放推算，需单列。目标是每组至少五首歌、50 次有效换行、无缺失参照，分别达到 95%。

This benchmark has not been repeated on v0.4.0. Minimized references are projections from two visible replays and must be reported separately. The goal is 95% in each window state with at least five songs, 50 scored transitions and no missing references per group.
