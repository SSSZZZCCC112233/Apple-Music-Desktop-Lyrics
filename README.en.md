# Apple Music Desktop Lyrics

[简体中文](README.md) · **English**　 |　 Windows 11 x64 · C++20 · [MIT](LICENSE)

Keep the current and next lines above your other windows, even when Apple Music is minimized. Click through the lyrics while you work. Rest the pointer over them when you need playback controls.

**[Download v0.3.1 for Windows x64](https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics/releases/download/v0.3.1/AppleMusicLyrics-Setup-0.3.1-x64.exe)** · [Release notes and checksum](https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics/releases/tag/v0.3.1) · [Report an issue](https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics/issues)

![Two-line desktop lyrics with hover controls](docs/images/overlay.png)

*Rendered with the app’s drawing code using original demo text over a gradient backdrop.*

## Quick start

1. Open Apple Music for Windows and check that a song has time-synced lyrics in its built-in lyrics panel.
2. Run the installer. It installs for the current Windows user and starts a small watcher at sign-in. The installer is unsigned. Check its SHA-256 against the release page before running it.
3. Play a song. At the first prompt, choose whether the companion may open the lyrics panel while the player is visible. If you decline, open the panel manually or minimize Apple Music so the companion can try to open it in the background. You can change this choice from the tray menu.

The first release has a Simplified Chinese interface. You do not need Python, PowerShell 7 or a browser component to run the installed app.

| Task | How |
| --- | --- |
| Click through the overlay | Even when unlocked, text and empty space normally pass clicks through. Moving away restores click-through immediately |
| Interact with lyrics | Rest the pointer for **2 seconds** to reveal the toolbar. Then drag text to move, drag edges to resize or click a button |
| Adjust the delay | Open 设置 (Settings) → 控制栏悬停时间 (Toolbar hover time). Choose 0.1–10 seconds in 0.1-second steps |
| Keep clicks passing through | Press **Ctrl + Alt + L** to lock or unlock. If the shortcut is taken, use the tray menu |
| Change the style | Open 设置 or choose 歌词外观 (Appearance) in the tray. Customize each line, preview changes and exchange themes as JSON |
| Control playback | Skip tracks, pause or resume. Seeking requires a writable playback control. Volume affects only the matching Apple Music audio session |
| Delay early lyrics | Use the offset button to add 0–3000 ms of delay |
| Hide or quit | The overlay hides after about 5 seconds on pause. Restore a hidden overlay from the tray. After quitting, launch it from Start or reopen Apple Music |

<details>
<summary>Appearance settings</summary>

![Line styles and toolbar hover time](docs/images/settings.png)

Choose a native, minimal white or neon gradient preset. Adjust typeface, size, weight, letter and line spacing, color, opacity, outline, shadow, gradient and glow. Cover-based colors are optional.

</details>

## Sync and limitations

- Sync is line by line. The second line normally shows the next lyric. Word timing and paired translations are unavailable in this release. Songs without timed lyrics may show track information only. The app leaves your library unchanged when it cannot verify favorite status.
- **Full-track sync in v0.3.1** uses playback time after validation, even when the panel stops scrolling or the player is minimized. Short pauses keep the previous line. Gaps of at least four seconds preview the next line. The final line stays through the outro. Slow panels are retried with backoff. Cache retries skip older files already ruled out for this track. Each pass checks up to 32 files and reads up to 8 MiB. Without verified timing, panel tracking and manual scrolling remain available.
- **Local files take priority.** Choose 本曲选择 LRC / TTML… in the tray menu for the current play. For future playback, open the local lyrics folder and add `Artist - Title.lrc` or `Artist - Title.ttml`. Replace invalid filename characters with underscores. Choose 恢复自动匹配并重试 to reload. Use matching UTF-8 files up to 512 KiB. TTML support covers paragraphs with absolute begin and optional end times. Relative timing and word animation are unsupported.
- **Apple Music timing** is opt-in via the tray. After local files, the app can check Apple Music’s cached lyrics for matching duration and line order before going online. This works without screen capture when minimized. Missing or conflicting timing falls back to other sources.
- **Optional online matching** is off by default. Enable 允许联网匹配时间轴（LRCLIB） in the tray. When no usable local file is found, the app sends title, artist, album if available and duration to [LRCLIB](https://lrclib.net/docs). It may search again by title if the lookup returns no usable match. It never sends your Apple account or lyric text. The app checks the native line sequence and requires playback calibration for fallback results. Check the current match status in the tray menu.
- In an earlier core build, 131 of 144 verifiable transitions (**90.97%**) displayed the correct line within 0–300 ms of Apple Music’s highlight. The five-song test ran on one machine. Another 39 transitions lacked a reliable reference. This test has not been repeated on v0.3.1. [Method and results](docs/DEVELOPMENT.md)

## Current stage and roadmap

v0.3.1 provides the core desktop lyrics experience. Future releases will refine the visual design and interaction, improve timing coverage and pursue the 95% synchronization target while keeping the native Win32/C++ app lightweight.

- [ ] **Typography and motion** — Improve line transitions, long-line scrolling and contrast on light backgrounds.
- [ ] **Progress within a line** — Gently highlight the current word or character when reliable timing is available.
- [ ] **95% line sync** — Aim for at least 95% correct transitions within 300 ms after the native highlight in each window state, measured separately for normal, minimized and restored playback. Early, wrong and missing lines count as failures.
- [ ] **Liquid Glass** — Explore optional translucent surfaces and lighting while keeping a lightweight mode.
- [ ] **Language selection** — Add a UI language picker, starting with Simplified Chinese and English.

## Privacy and development

The app reads playback state and lyrics through Windows media sessions and UI Automation. Lyrics and artwork stay in memory. Preferences live in `%LOCALAPPDATA%\AppleMusicLyrics\preferences.json`. Uninstalling removes the startup entry and leaves your preferences in place.

[Build and test](docs/DEVELOPMENT.md) · [Contribute](CONTRIBUTING.md) · [MIT license](LICENSE)

An independent community project, unaffiliated with Apple Inc. The license covers the project code and grants no rights to music, lyrics, artwork or Apple trademarks.
