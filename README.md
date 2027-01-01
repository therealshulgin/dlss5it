<p align="center">
  <img src="assets/dlss5it.svg" width="82" height="82" alt="">
</p>

<h1 align="center">DLSS5IT</h1>

<p align="center">
  <strong>Drag a transparent window over a game, photo or video to apply DLSS 5 Neural Rendering in real time.</strong>
</p>

<p align="center">
  <a href="https://github.com/therealshulgin/dlss5it/releases/download/v1.8/DLSS5IT-1.8-windows-x64.zip"><strong>Download for Windows x64</strong></a> ·
  <a href="#get-started-on-windows">Get started</a> ·
  <a href="#gpu-compatibility">GPU support</a> ·
  <a href="#live">Live</a> ·
  <a href="#amd-fsr-31-frame-generation">AMD FG</a> ·
  <a href="#nvidia-frame-generation">NVIDIA FG</a> ·
  <a href="#build">Build</a> ·
  <a href="#add-your-own-dll">Bring your own DLL</a> ·
  <a href="#first-run">First run</a> ·
  <a href="#shortcuts">Shortcuts</a> ·
  <a href="docs/STUDIO.md">Guide en français</a>
</p>

[![DLSS5IT Live in English with Floating window, AMD FSR 3.1 frame generation at 2× and Original detail at 50% scale selected](docs/images/live.png)](docs/images/live.png)

**Neural rendering requires [your own compatible `nvngx_dlssnr.dll`](#add-your-own-dll).** The Windows ZIP includes the matching adapter and AMD frame generation runtime. You supply the model and any optional NVIDIA DLLs.

## What it looks like

[![One 4K frame of the Gate Run test game. From left to right, the original, one pass and five passes. The light turns warmer and the floor gains reflections](docs/images/before-after.png)](docs/images/before-after.png)

One frame of [Gate Run](docs/FLUX-GPU.md#gate-run), the test game in this repository, at 4K with the model working at 50% scale. Each extra pass goes further from the original. Your result depends on the model, the scene and the [pass count](#rendering-and-hud-protection).

## What's new in 1.8

- **Sharp text and fine lines below 100% scale.** 1.7 enlarged the whole model image, so small details turned soft. DLSS5IT now keeps the full-resolution capture and adds only what the model changed. At 50% scale and one pass, fine edges keep 96% of their full-scale strength, up from 22%. The choice called **GPU bilinear** in 1.7 is now **[Original detail](#processing-resolution)**.
- **Clean FSR frames in fast motion.** In 1.7, FSR showed a double image once the picture moved more than 7 pixels between two captures at the processing resolution, which a quick camera turn easily does. FSR now follows motion up to 128 pixels at 1080p and 256 at 4K. It also keeps a fixed crosshair whole on a moving background. There is nothing to set. If a translucent panel still flickers, draw a **Manual HUD region** over it.
- **Super Resolution survives an engine error.** In 1.7, reopening Live after an engine or capture error could crash the app when DLSS Super Resolution was on, and NVIDIA frame generation stayed unavailable. Live now reopens with both.
- **A faster network.** Some model files contain a second, smaller network. **Model → Network → Fast** runs it when your file has one. It took 41 to 46% less GPU time in our tests. The picture changes, usually with a lighter effect at one pass.

[![The same text at 50% scale and one pass, enlarged twice. The original capture, then 1.7 with soft edges, then 1.8 with sharp edges](docs/images/detail.png)](docs/images/detail.png)

These results come from still images, rendered sequences and a test bench. We have not measured 1.8 in a real game in motion yet. [Measurements and known limits](docs/VALIDATION.md#mesures-1-8)

### Added in 1.7

- **[AMD FSR 3.1 frame generation](#amd-fsr-31-frame-generation)** is the default for fresh installs. Choose **Off**, **AMD FSR 3.1** or **[NVIDIA DLSS-G](#nvidia-frame-generation)** directly in Live. **Last submission** shows whether generation is active.
- **[Processing resolution](#processing-resolution)** separates the model's working size from the output size. Try experimental **DLSS Super Resolution** or keep the default **Original detail**.
- **[Auto HUD protection](#rendering-and-hud-protection)** can restore crosshairs and other fixed details while the background moves. Updated reconstruction and temporal stabilization reduce trails when objects uncover the background.
- **[DXGI capture, adaptive neural cadence and hardware calibration](#capture-and-performance)** let you tune capture and rendering to your GPU and display. The panel no longer reads back a duplicate preview. View the result in the output window or save a PNG on demand.

[Release notes](https://github.com/therealshulgin/dlss5it/releases/tag/v1.8) · [All versions](https://github.com/therealshulgin/dlss5it/releases) · [THE FINALS measurements](#example-timings-on-one-test-system) · [Roadmap](ROADMAP.md)

## Get started on Windows

1. Download [**DLSS5IT-1.8-windows-x64.zip**](https://github.com/therealshulgin/dlss5it/releases/download/v1.8/DLSS5IT-1.8-windows-x64.zip) and extract it to a writable folder. The ZIP also includes Optical Flow support, a sample GPU source and an optional ReShade add-on.
2. Place [your compatible model](#add-your-own-dll) at `local\model\nvngx_dlssnr.dll` inside the extracted folder. Keep the included `lens-nvngx.dll` beside `DLSS5IT.exe`.
3. Run **DLSS5IT.exe**, choose **Live → Floating window → Open window** and drag the window over a photo or game. Press **Ctrl + Alt + E** to compare the original and the processed image. [First run](#first-run) covers passes, window locking and shortcuts.

<a id="online-games"></a>

**Playing online? Check the game's rules first.** DLSS5IT shows its result in a window on top of the game, whichever capture method you use. Some games ban that kind of window. Since July 2026, [THE FINALS treats third-party overlays such as Crosshair X as a breach of its fair use policy](https://www.reachthefinals.com/patchnotes/11-00) and won't start while one is running. Embark also [recommends turning off non-essential tools and overlays](https://id.embark.games/the-finals/support/faq/200-ban-enforcement-policy) while playing. Our own tests in THE FINALS stayed in the training range. They don't mean the game allows DLSS5IT or that your account is safe. When in doubt, stick to offline games, photos and videos.

**Missing a DLL?** The startup dialog lists missing required files and their full paths. Restore `lens-nvngx.dll` from the matching ZIP and select **Retry**. If only the model is missing, choose **OK** to open the panel and add it before starting neural rendering. If Windows reports a missing MSVCP140 or VCRUNTIME140 file, install the [Microsoft Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).

**Upgrading?** Close DLSS5IT and back up your `local` folder. Extract the new ZIP over your DLSS5IT folder and replace the files, so the executable, adapter and AMD runtime match. Your model, preferences and profiles stay in place. To use a new folder instead, copy the model, the `preferences` files, `app-profiles` and any NVIDIA DLLs from the old `local` folder before you first open 1.8. Version 1.8 reads older settings and saves them in format 14. Version 1.7 can't read an application profile saved by 1.8, so keep that backup if you may go back. Profiles that used Local GPU or predate frame generation request FSR 2×. An explicit **Off** stays off. NVIDIA generation is a per-session choice.

## GPU compatibility

DLSS5IT targets **Windows 11 x64 and GeForce RTX 40 Series or newer**, with experimental support for **GeForce RTX 30 Series**. The [automatic GPU selector](src/adapter_selection.hpp) recognizes desktop and laptop models and prefers RTX 40 Series and newer when multiple GPUs are present.

| Feature | What matters on your PC |
|---|---|
| Neural rendering | Your [model](#add-your-own-dll) must support the selected GPU and driver. Start with one pass. If the game slows down, set **Frame generation** to **Off**. |
| [DLSS Super Resolution](#processing-resolution) | Optional. Requires a signed x64 `nvngx_dlss.dll` and a compatible GPU and driver. |
| NVIDIA frame generation | Optional. Live shows the factors available with your GPU, driver and [generation runtime](#nvidia-frame-generation). |
| [AMD FSR 3.1 frame generation](docs/FSR-FG.md) | On by default. Requires the included AMD runtime and an output of at least 128 × 128. Neural rendering still requires a compatible NVIDIA GPU and your NR model. |
| Direct GPU input | A compatible source and DLSS5IT must share the same GPU. Try Windows capture if your game and DLSS5IT run on different GPUs. |

**Tune for your display.** Start with Windows capture. Check source FPS and GPU time in Live. If the game slows down, reduce Scale or try Auto scale before adding frame generation. Compare the same scene after each change.

**Test coverage.** Our [game tests](docs/VALIDATION.md#finals-hud) ran on an RTX 4090 with version 1.7. The [1.8 checks](docs/VALIDATION.md#version-1-8) used the same card with known images and sequences. An [earlier Streamline kit](docs/VALIDATION.md#r3-3080) ran on an RTX 3080 Laptop GPU. The current Live generation path still needs testing on that machine. Results on other cards are welcome, including working configurations. [Share a GPU report](https://github.com/therealshulgin/dlss5it/issues/new?template=gpu-report.md).

### Example timings on one test system

We repeated jumps in **THE FINALS** training range with version 1.7 and the game in focus. Each row covers 15 seconds on an RTX 4090, with DXGI desktop capture and output at 4K 60 Hz, one decoupled neural pass at 1080p, Auto HUD protection and temporal stabilization. The test harness slowed capture for the FSR 2× rows to give interpolation room. The game settings stayed the same.

| Frame generation | Capture input | DLSS SR | Fresh frames | Neural updates | Generated frames accepted | Median | p95 |
|---|---|---|---:|---:|---:|---:|---:|
| Off | Unrestricted | Off | 881 | 553 | 0 | 4.45 ms | 9.02 ms |
| FSR requested, 1× effective | Unrestricted | Off | 888 | 533 | 0 | 4.28 ms | 7.96 ms |
| FSR 2× | Slowed | Off | 449 | 305 | 441 | 20.55 ms | 22.58 ms |
| NVIDIA 2× parallel | Unrestricted | Off | 450 | 301 | 450 | 22.29 ms | 25.45 ms |
| FSR 2× | Slowed | On | 449 | 301 | 436 | 24.44 ms | 31.63 ms |
| NVIDIA 2× parallel | Unrestricted | On | 443 | 278 | 443 | 29.59 ms | 38.13 ms |

The timer starts when acquisition finishes and stops at the start of the real frame’s `Present` call. It includes any wait for an intermediate frame and excludes game rendering, capture wait and display scanout. The test recorded fresh captures and completed neural updates separately because the model runs on its own queue. With DLSS SR off, DXGI reported consecutive refreshes for 431 of the 441 FSR pairs and 448 of the 450 NVIDIA pairs. The counts measure submissions and refresh observations. Actual visibility and input latency require separate measurements.

In 1.8, FSR uses about 0.9 ms more GPU time per generated frame with this output and scale, measured on a test bench.

[Full results and limitations](docs/VALIDATION.md#finals-hud) · [Earlier decoupled rendering benchmarks](docs/PIPELINE.md#orbit-decouple)

## Live controls

**Keep the controls open in full screen.** Choose **Hide panel** or press **Ctrl + Alt + L** when you're ready to play. In **Live → Rendering**, click **Effect key** and press a key such as **F8** to replace **Ctrl + Alt + E**. DLSS5IT reserves the key only during capture.

**See when the effect is active.** Under **On-screen indicators**, choose a top corner and enable **DLSS5 ON indicator** for tracking and full screen or **FPS and GPU time** in any mode. Both are optional and off by default.

**Tune performance in Live.** For a baseline, select **Off** under **Frame generation**. Auto scale, Half Rate and decoupled rendering start off. Decoupled rendering suspends Half Rate, and comparison, freeze and Live loop use synchronous rendering.

| Control | What it changes |
|---|---|
| **Auto scale** | Adjusts internal resolution within the GPU budget for 30, 60 or 120 source FPS. The scale slider sets the ceiling. Window size and pass count stay fixed. |
| **Half Rate** | Runs the model on alternating captures and carries the previous correction onto new pixels using motion. Scene cuts force a fresh evaluation. |
| **Frame generation** | Choose **Off**, [AMD FSR 3.1](docs/FSR-FG.md) at a fixed 2× or a supported [NVIDIA DLSS-G](#nvidia-frame-generation) factor. Only one generator can run at a time. |
| **Decoupled rendering** | Applies the latest usable neural correction to a fresh capture while the model runs on a separate queue. The original image appears when a correction is too old or the scene changes. |

Interpolation can add latency. The budget limits scheduling and cannot guarantee end-to-end latency. For fast games, try Half Rate alone first. **Statistics** distinguishes source FPS, neural processing rate and submissions to DXGI. A display can show fewer frames than the app submits. [Details and test protocol](docs/CADENCE.md).

**Small windows.** A GPU hang occurred during a test at an internal resolution of 64 × 64. Live temporarily shows the original image if the scale ceiling would produce exactly that size. Increase **Scale** or enlarge the source to resume the effect. Auto scale avoids this size whenever the ceiling allows it. [Regression tests and remaining checks](docs/VALIDATION.md#stabilite).

## AMD FSR 3.1 frame generation

The Windows ZIP includes the verified x64 `local\fsr\amd_fidelityfx_dx12.dll` from [AMD FidelityFX SDK 1.1.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v1.1.4). Keep it in place. If the file is missing or incompatible, FSR becomes unavailable and Live keeps the preference for the next launch. Hover over the disabled button for details.

Try **AMD FSR 3.1** with one neural pass at 50% scale and compare the same scene with **Off**. Check **Last submission** while running. At 1× only the real frame was submitted. At 2× DXGI accepted an intermediate frame and the real frame. FSR can stay at 1× if the input already fills the display's refresh rate. Adjust **Rendering → MFG budget** to limit the time available for interpolation. [How FSR works](docs/FSR-FG.md)

## Processing resolution

At 50% on a 4K output, the model works at 1920 × 1080. **Original detail**, the default, keeps the full-resolution capture and adds only what the model changed. In 1.7 this choice was called **GPU bilinear** and enlarged the whole model image instead, as **Live loop** still does. At **100%** nothing is resized.

To try experimental **[DLSS Super Resolution](docs/SUPER-RESOLUTION.md)**, close the app and put your signed x64 `nvngx_dlss.dll` in `local\streamline-2.14.16\bin\x64\`. Keep the [NR model](#add-your-own-dll) in place. Restart, open **Live → Processing resolution**, choose **DLSS Super Resolution → Quality** and check the active method while running. DLSS5IT estimates motion and depth from captured pixels. Watch for ghosting on fast movement. Unsupported sizes fall back to **Original detail**. You can use either upscaler with frame generation off.

## NVIDIA frame generation

**NVIDIA DLSS-G is experimental and always opt-in.** To try it, add the official frame generation DLL alongside your existing neural rendering setup. The game keeps keyboard and mouse focus while DLSS5IT submits the frames to its own window.

| File relative to `DLSS5IT.exe` | Purpose | Where to get it |
|---|---|---|
| `lens-nvngx.dll` | Adapter for neural rendering | Included in the DLSS5IT ZIP |
| `local\model\nvngx_dlssnr.dll` | Neural rendering model | [Your compatible community build](#add-your-own-dll) |
| `local\streamline-2.14.16\bin\x64\nvngx_dlssg.dll` | Optional NVIDIA frame generation | [NVIDIA Streamline SDK 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) |
| `local\streamline-2.14.16\bin\x64\nvngx_dlss.dll` | Optional Super Resolution | Your signed x64 copy from the [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS) |

1. Close DLSS5IT. From `streamline-sdk-v2.14.16.zip`, copy only the signed `bin\x64\nvngx_dlssg.dll` into the folder shown above. Leave the game directory untouched.
2. Restart DLSS5IT and open an output in Live. Under **Frame generation**, select **NVIDIA DLSS-G** and **2×**. Return focus to the game and compare with generation off.
3. Try **Adaptive MFG** to treat the factor as a ceiling. **Decoupled generation** lets the next capture overlap the current pair. Profiles keep your previous **AMD FSR 3.1** or **Off** setting. If **NVIDIA DLSS-G** is unavailable, hover over the disabled button for details.

**Which factors work?** Check the list on your system and try the lowest available factor first. In our tests, the official DLL offered **2× on an RTX 4090**. A [separate SM86 test](docs/VALIDATION.md#finals-ngx) reached 6× on the same card in THE FINALS, with higher latency and visible distortion on jumps. You supply the model and the NVIDIA generation DLL separately.

[GPU compatibility](#gpu-compatibility) · [Technical details and test coverage](docs/DLSS-G.md)

## Capture and performance

Three optional settings in **Rendering** adapt capture and processing to your system.

- **Prefer DXGI capture** tries Desktop Duplication for a local floating window or full screen. Turn off **Remote desktop** before opening the output on a local monitor. Keep it on for Moonlight, Parsec or screen sharing. Check the active capture path in Live.
- **Adaptive neural cadence** spaces out model updates under load while Live keeps processing new captures. Rapid motion and scene changes can request an earlier update.
  - **Motion priority** can shorten a pass chain during fast movement or when the model struggles to keep up with a changing scene. Still images get the full pass count. Live shows how many passes produced the current correction. Leave this off for fixed-pass comparisons.
- **Hardware calibration** uses display refresh, measured GPU time and the local video memory budget to adjust the working scale within your limit. It runs in the current session and leaves your manual settings intact.

All three start off. See the [setup guide and measurements](docs/ADAPTATION.md) for the trade-off between update rate and correction age.

### Direct input and comparison

- **Direct GPU input** reads a shared texture from a compatible app or the optional [ReShade add-on for DirectX 11, DirectX 12 and Vulkan games](#game-capture). To try it without modifying a game, run **DLSS5IT-Source.exe**, choose **Track window → DLSS5IT Source** and start tracking. Press **G** in the source to switch sharing off and on. Watch the status bar switch between **Direct GPU** and **Windows capture**.
- **Compare passes in Live.** Turn on **Compare** to see how the picture changes between passes. Try the split view on a moving scene or freeze a frame to inspect a small detail. The [same controls](docs/STUDIO.md#comparer) work in the floating window, tracked window and full screen.

## Live

### Floating window

Move the window by its title bar and resize it by the edges. The floating result stays above the controls even when you drag the panel underneath it. The overlay keeps showing the current source and leaves keyboard focus with the active app.

Use **Opacity** to blend the processed image with the original, or press **Ctrl + Alt + E** to switch between them. Once the window is in place, press **Ctrl + Alt + L** to lock it, hide the title bar and send clicks to the app underneath. Press the shortcut again to move or resize it.

To follow a moving or resizable game, select **Track window**, choose the **Source** and click **Start tracking**. Tracking pauses when the app is minimized or loses the foreground to another app. To cover the display, choose **Full screen → Go full screen**. The panel stays open. **Back** returns to the previous mode even while waiting for a source.

### Rendering and HUD protection

In all three modes, you can adjust **Passes** from **1 to 100** while capture is running. By default, each extra pass feeds the result back through the model, which can invent details and reduce the frame rate. Open **Model** to adjust intensity, tone and structure.

Toggle **NVIDIA Optical Flow** and **Temporal stabilization** independently. Decoupled rendering checks newly exposed edges before reusing a correction from an earlier frame.

Try **Auto HUD protection** on a crosshair. It looks for fixed details against moving backgrounds, light strokes with dark outlines and small bright dots. This experimental option starts off. It can miss moving or translucent elements and preserve some background details. See the [training range tests](docs/VALIDATION.md#finals-hud). FSR frames already keep a fixed crosshair in place without it. This option also keeps the model from changing the crosshair on real frames, and it covers NVIDIA frame generation.

Use **Manual HUD regions** to draw up to four areas on the grid for text, health bars or subtitles. Check their position in the output window. Manual regions work with or without automatic detection.

[![Live HUD editor with Auto HUD protection enabled and a manual region along the top edge](docs/images/hud-editor.png)](docs/images/hud-editor.png)

### Local and remote displays

Leave **Remote desktop** on for Moonlight, Parsec or screen sharing. This is the default. Floating and full-screen modes process one application at a time, prioritizing the window under the center. The rest stays transparent. Window capture can reveal parts of that application covered by other windows.

For the whole desktop on a local monitor, stop capture and turn **Remote desktop** off. Windows then excludes DLSS5IT from desktop capture to prevent feedback. This can hide the panel and output from a remote viewer. **Ctrl + Alt + X** stops capture and restores the panel.

## Build

The [Windows download](https://github.com/therealshulgin/dlss5it/releases/tag/v1.8) includes the app and the optional game add-on. Follow the steps below if you want to compile them yourself.

Use **PowerShell 7** with Git and **Visual Studio 2022** or its Build Tools. Install **Desktop development with C++**, the x64 MSVC toolchain, **C++ CMake tools for Windows** (CMake 3.24 or newer) and a Windows SDK that includes `fxc.exe`. The tested SDK is `10.0.26100.0`. CMake precompiles the [presentation](src/blend.hlsl), [frame synthesis](src/synthesis.hlsl), [FSR motion search](src/far_motion.hlsl) and [overlay protection](src/overlay_guard.hlsl) shaders and embeds them in the application. If the SDK is installed in a custom location, set `LENS_FXC` in the CMake cache to the full path of `fxc.exe`.

```powershell
git clone https://github.com/therealshulgin/dlss5it.git
Set-Location dlss5it
.\tools\get-ngx.ps1
.\tools\build.ps1 -Studio -Config Release
```

[The NGX setup script](tools/get-ngx.ps1) fetches pinned SDK headers and link libraries. [The build script](tools/build.ps1) prepares Dear ImGui, compiles the app and runs the CPU tests. These dependencies are verified locally under `local/`. You can build and run the tests without the model.

**AMD FSR 3.1 Frame Generation** is included by default with `-Studio`. The build runs [get-fsr.ps1](tools/get-fsr.ps1) to fetch and verify the [FidelityFX SDK 1.1.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v1.1.4) headers, license and signed x64 runtime at `local\fsr\amd_fidelityfx_dx12.dll`. Add `-Fsr:$false` to build without FSR. The runtime is optional on disk. DLSS5IT downloads nothing at startup. See the [setup guide](docs/FSR-FG.md) for limitations and troubleshooting.

**Internal testing only.** The previous Local GPU interpolator remains available for comparisons with `.\tools\build.ps1 -Studio -LocalFG`. The Windows ZIP omits this engine.

To enable **NVIDIA frame generation** in a source build, use `.\tools\build.ps1 -Studio -DlssG`. This also keeps FSR available. The script runs [get-streamline.ps1](tools/get-streamline.ps1) to download and verify the pinned SDK under `local/`. For every optional component, use `.\tools\build.ps1 -Studio -DlssG -Optical -ReShade -Vulkan` with the CUDA Toolkit installed. The `v1.8` tag matches the ZIP.

**Optional NVIDIA Optical Flow** requires the CUDA Toolkit. With the toolkit installed, use the following build command to enable hardware motion estimation and run the GPU tests. Temporal stabilization and HUD protection also work without Optical Flow.

```powershell
.\tools\build.ps1 -Studio -Optical -Config Release -GpuTests
```

<a id="game-capture"></a>

### Direct GPU capture for games

The Windows ZIP includes an optional add-on in `ReShade\` for **64-bit DirectX 11, DirectX 12 and Vulkan games**. Use it only with games that explicitly allow ReShade and third-party add-ons. ReShade itself is a separate installation. Start with a windowed or borderless SDR game that already has **ReShade 6.8.0 with full add-on support** configured for that game. If a game uses anti-cheat or restricts add-ons, leave this add-on out. Windows capture adds nothing to the game itself, but the output window is still an overlay, so [the game's rules apply](#online-games).

If you downloaded the ZIP, skip the build command. To compile the add-on from source, run this after the NGX setup above.

```powershell
.\tools\build.ps1 -Studio -ReShade -Vulkan -Optical
```

Without the CUDA Toolkit, leave out `-Optical`. For DirectX 11 and 12 only, leave out `-Vulkan`. The scripts verify the [ReShade SDK files](tools/get-reshade-sdk.ps1) and optional [Vulkan headers and shader compiler](tools/get-vulkan.ps1) locally. The Vulkan build requires the Windows Vulkan loader from the GPU driver. The build leaves game files and system settings untouched.

1. Close the game. From the extracted `ReShade\` folder or the source build’s `build\Release-ON\Release\` folder, copy **only** `DLSS5IT-Game.addon64` and `LICENSE-ReShade.txt` next to the game's local ReShade runtime or into its game-specific add-on directory. For Vulkan, keep the layer scoped to this game and leave `dxgi.dll` out of the setup. Keep `lens-nvngx.dll` beside DLSS5IT and `nvngx_dlssnr.dll` in [its private folder](#add-your-own-dll). Never copy either DLL into the game.
2. Launch the game and check that **DLSS5IT** appears in ReShade's add-on list. Close the ReShade overlay because it can appear in the captured image. Run **DLSS5IT.exe** on the same GPU, under the same Windows account and session.
3. In **Live → Track window**, select the game's rendering window, turn on **Rendering → Prefer direct GPU input** and click **Start tracking**. Let the game draw several frames. **Ctrl + Alt + L** brings the panel back. Check the status bar for **Direct GPU**.

The add-on shares frames on demand. DirectX capture includes the ReShade overlay, while Vulkan records its copy before ReShade effects. It accepts an unprotected, single-sample SDR RGBA8 or BGRA8 back buffer matching the client size. DirectX 12 and Vulkan also need GPU texture sharing with Direct3D 11 on the same adapter. Vulkan requires a copyable swap chain in the sRGB color space, Win32 external memory and timeline semaphores. See the [API requirements and troubleshooting guide](docs/FLUX-GPU.md#jeux) in French.

DLSS5IT falls back to **Windows capture** if the shared texture is missing or incompatible. Turn off **Prefer direct GPU input** to force Windows capture, or press **Ctrl + Alt + X** to stop. To uninstall, close the game and remove only the two files you added.

**DirectX 11 only.** The optional [one-frame queue](docs/FLUX-GPU.md#file-dxgi) is off by default. It affects the game's D3D11 device while sharing. To try it, close the game and add `LimitFrameQueue=1` under `[DLSS5IT]` in its ReShade configuration. Use `0` to disable it.

For a controlled test, [set up Gate Run](docs/FLUX-GPU.md#gate-run) in a separate directory for each API. Use `tools\sources.ps1` with `-GameApi DX12` for `GateRun12.exe` or `-GameApi Vulkan` for `GateRunVk.exe`. The Vulkan test uses a local `ReShade.ini` and the official `ReShade64.json` and `ReShade64.dll` for that process only. See the [DirectX 11](docs/LATENCE.md#gate-run) and [DirectX 12 and Vulkan](docs/LATENCE.md#jeux-explicites) test notes.

## Add your own DLL

DLSS5IT accepts compatible community builds of `nvngx_dlssnr.dll`. The [Windows ZIP](https://github.com/therealshulgin/dlss5it/releases/download/v1.8/DLSS5IT-1.8-windows-x64.zip) includes everything else needed for neural rendering on a supported setup.

1. Close DLSS5IT. Open or create `local\model\` in the extracted folder. For a source build, create that directory at the repository root.
2. Place your chosen x64 DLL there as **`nvngx_dlssnr.dll`**, replacing any previous copy. Keep the matching `lens-nvngx.dll` adapter beside `DLSS5IT.exe`.
3. Reopen DLSS5IT and start neural rendering. The app loads the file automatically on first use. Switching models requires no rebuild or confirmation.

The DLL must support the [NGX D3D12 interface for feature 18](docs/TECHNIQUE.md#modele). The [loader](src/model_file.cpp) records SHA-256 and Authenticode status for diagnostics. It has no version or hash allowlist. Compatibility can vary by GPU and driver.

**Only use a DLL from a source you trust.** Its code runs inside DLSS5IT. Keep your copy out of commits, release archives and issue attachments.

The Windows ZIP puts the app and its adapter at the top level. A source build uses this layout instead.

```text
dlss5it/
├── local/model/
│   └── nvngx_dlssnr.dll      Your private copy
└── build/Release-ON/Release/
    ├── DLSS5IT-Source.exe   Optional test source for PNGs and direct GPU input
    ├── DLSS5IT.exe           Desktop app
    └── lens-nvngx.dll        Built from this repository
```

## First run

Open **DLSS5IT.exe** in the extracted folder. Opening the panel does not start desktop capture. For a source build, launch from the repository root with this command.

```powershell
.\build\Release-ON\Release\DLSS5IT.exe
```

1. **Open a photo or a windowed game.** Choose **Live → Floating window → Open window**. Start with **1 pass** and **100%** scale. Select **Off** for a first comparison without generated frames.
2. **Compare the effect.** Center the floating window on the photo or game and press **Ctrl + Alt + E** to toggle processing. Try **3** or **10** neural passes. Each new frame starts a fresh sequence. **Live loop** carries feedback across frames.
3. **Return to your game.** Press **Ctrl + Alt + L** to lock the window. Press **Ctrl + Alt + X** when you want to stop capture.

**EN / FR** switches languages immediately. **Reset settings** restores the rendering, model and display defaults. It keeps saved profiles, language and the active capture. Resetting also restores **AMD FSR 3.1** when available, otherwise **Off**.

## Shortcuts

| While capturing | Action |
|---|---|
| **Ctrl + Alt + X** | Stop capture and restore the panel |
| **Ctrl + Alt + E** | Toggle neural rendering. Customize it under **Live → Rendering → Effect key** |
| **Ctrl + Alt + Page Up / Page Down** | Add or remove one pass, from 1 to 100 |
| **Ctrl + Alt + L** | Lock or unlock the floating window, or toggle the panel in the other modes |
| **Ctrl + Alt + F** | Switch to full screen or return to the previous mode |
| **Ctrl + Alt + C** | Freeze the source in place or resume live capture |

## Compare passes in Live

Open the floating window over a game, photo or video. You can also drop a PNG onto **DLSS5IT-Source.exe** and track its [window](docs/FLUX-GPU.md).

1. In **Rendering**, set **Passes** to **10**. Scroll to **Display and loop** and turn on **Compare**. Set **Reference** to **0** for the original or **9** to see what the last pass changes. Protected HUD regions stay intact in both views. Editing those regions temporarily hides the comparison.
2. Choose **Wipe** and adjust **Split**, or use **Side by side**. Switch to **Difference** and use **Amplify** to reveal subtle changes. Set **Zoom** up to **16×** and use **Center X** and **Center Y** to align both views on the same detail. **Fit image** restores the full frame.
3. Choose **Freeze frame** or press **Ctrl + Alt + C**. The panel and output window stay in place. Vary **Passes** from 1 to 100. From two passes onward, adjust **Pass feedback** from 0 to 1. At 1, each pass after the first uses the full output of the previous pass. Leave **Live loop** off to isolate each run. Its feedback acts between frames, even when the source is frozen.
4. **Save PNG** in the header writes the rendered image, including the comparison if enabled. Choose **Resume** or press **Ctrl + Alt + C** again. Changing the source, capture area or capture mode also releases the frozen frame.

## Limits and further reading

Windowed and borderless apps on a single SDR display are the tested setup. Exclusive full screen, HDR and mixed-DPI displays remain unverified. Protected content may appear black. DLSS5IT estimates motion from captured frames. The model uses constant depth by default. You can enable [estimated depth](docs/PROFONDEUR.md) for experiments.

The engineering notes and measurement reports are in French.

| Topic | Documentation |
|---|---|
| Getting started | [User guide](docs/STUDIO.md) · [Compatibility](docs/COMPATIBILITE.md) · [Validation](docs/VALIDATION.md) |
| Image experiments | [Visual drift up to 200 passes](docs/DERIVES.md) · [Test images](docs/CORPUS.md) · [Offline benchmark](docs/BANC.md) |
| Motion and timing | [Optical Flow](docs/OPTICAL-FLOW.md) · [Motion estimation](docs/MOUVEMENT.md) · [Latency](docs/LATENCE.md) · [Performance](docs/PERFORMANCES.md) |
| Internals | [Architecture](docs/TECHNIQUE.md) · [Test sources](docs/SOURCES.md) · [Roadmap](ROADMAP.md) · [Test plan](docs/PLAN-1.0.md) |

## License

DLSS5IT's original code is available under the [MIT License](LICENSE). The app uses [two MIT-licensed headers from MFG-Unlocker](third_party/MFG-Unlocker/README.md) by Michael Robles. Keep `LICENSE-MFG-Unlocker.txt` with the executable and `LICENSE-AMD.txt` with the AMD FidelityFX runtime. Third-party SDKs, libraries and the user-supplied model remain subject to their own terms. This is an independent project with no NVIDIA affiliation.
