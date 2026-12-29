<p align="center">
  <img src="assets/dlss5it.svg" width="82" height="82" alt="">
</p>

<h1 align="center">DLSS5IT</h1>

<p align="center">
  <strong>Drag a transparent window over a game, photo or video to apply DLSS 5 Neural Rendering in real time.</strong>
</p>

<p align="center">
  <a href="https://github.com/therealshulgin/dlss5it/releases/download/v1.6/DLSS5IT-1.6-windows-x64.zip"><strong>Download for Windows x64</strong></a> ·
  <a href="#get-started-on-windows">Get started</a> ·
  <a href="#live">Live</a> ·
  <a href="#nvidia-frame-generation">NVIDIA FG</a> ·
  <a href="#build">Build</a> ·
  <a href="#add-your-own-dll">Bring your own DLL</a> ·
  <a href="#first-run">First run</a> ·
  <a href="#shortcuts">Shortcuts</a> ·
  <a href="docs/STUDIO.md">Guide en français</a>
</p>

[![DLSS5IT Live in English with Floating window selected, direct GPU input enabled and the Open window button](docs/images/live.png)](docs/images/live.png)

**Neural rendering requires [your own compatible `nvngx_dlssnr.dll`](#add-your-own-dll).** The ZIP includes the adapter. DLSS5IT never bundles or downloads the model.

## What's new in 1.6

**Keep the game in focus while NVIDIA generates frames.** Select [NVIDIA DLSS-G](#nvidia-frame-generation) in Live. DLSS5IT sends the frames to its own window while your game keeps the keyboard and mouse. The Windows capture path requires no changes to the game.

- **Adaptive MFG** uses the selected factor as a ceiling. It can drop to real frames during fast motion or heavy GPU load and resume interpolation as conditions improve.
- **Decoupled generation** processes the next capture while the current pair is generated and sent. You can enable it independently of Adaptive MFG and decoupled neural rendering.
- **HUD protection** restores up to four marked regions on NVIDIA-generated frames. **GPU time** now includes the output work.

[Release notes](https://github.com/therealshulgin/dlss5it/releases/tag/v1.6) · [Test results](docs/VALIDATION.md#version-1-6) · [Roadmap](ROADMAP.md#version-1-6)

### How much time does 2× take?

| THE FINALS training range | Median | p95 | Pairs accepted at 2× |
|---|---:|---:|---:|
| Courtyard jumps, earlier build `2cedbb7` | 37.33 ms | 40.40 ms | 897 / 897 |
| Courtyard jumps, updated pacing | **16.85 ms** | **24.62 ms** | 898 / 898 |
| Short runs and jumps, looking down | 15.41 ms | 16.16 ms | 900 / 900 |

These development runs used an RTX 4090 with the **separate SM86 extension**, 4K Windows capture and output at 60 Hz, one neural pass at 1080p and fixed 2× with decoupled generation. The timer starts when capture finishes and stops at the start of the real frame’s `Present` call. It excludes game rendering, capture wait and display scanout. In the updated courtyard run, Windows reported both frames on consecutive refreshes for 836 of the 898 accepted pairs. The runs predate the final fixes.

[Full timing protocol and limitations](docs/VALIDATION.md#finals-x2) · [Earlier decoupled rendering benchmarks](docs/PIPELINE.md#orbit-decouple)

## Live controls

**Keep the controls open in full screen.** Choose **Hide panel** or press **Ctrl + Alt + L** when you're ready to play. In **Live → Rendering**, click **Effect key** and press a key such as **F8** to replace **Ctrl + Alt + E**. DLSS5IT reserves the key only during capture.

**See when the effect is active.** Under **On-screen indicators**, choose a top corner and enable **DLSS5 ON indicator** for tracking and full screen or **FPS and GPU time** in any mode. Both are optional and off by default.

**Tune performance in Live → Rendering.** The options below are off by default. Decoupled rendering suspends Half Rate, and comparison, freeze and Live loop use synchronous rendering.

| Control | What it changes |
|---|---|
| **Auto scale** | Adjusts internal resolution within the GPU budget for 30, 60 or 120 source FPS. The scale slider sets the ceiling. Window size and pass count stay fixed. |
| **Half Rate** | Runs the model on alternating captures and carries the previous correction onto new pixels using motion. Scene cuts force a fresh evaluation. |
| **Frame generation** | Choose **Auto** or **2×–6×** for local D3D12 interpolation with the [MFG-Unlocker](third_party/MFG-Unlocker) count controller, or select an available [NVIDIA DLSS-G](#nvidia-frame-generation) factor. |
| **Decoupled rendering** | Applies the latest usable neural correction to a fresh capture while the model runs on a separate queue. The original image appears when a correction is too old or the scene changes. |

Interpolation can add latency. The budget limits scheduling and cannot guarantee end-to-end latency. For fast games, try Half Rate alone first. **Statistics** distinguishes source FPS, neural processing rate and submissions to DXGI. A display can show fewer frames than the app submits. [Details and test protocol](docs/CADENCE.md).

**Small windows.** A GPU hang occurred during a test at an internal resolution of 64 × 64. Live temporarily shows the original image if the scale ceiling would produce exactly that size. Increase **Scale** or enlarge the source to resume the effect. Auto scale avoids this size whenever the ceiling allows it. [Regression tests and remaining checks](docs/VALIDATION.md#stabilite).

## NVIDIA frame generation

**Experimental and off by default.** The standard ZIP supports two independent paths. Local interpolation works out of the box. To try NVIDIA DLSS-G, add the official frame generation DLL alongside your existing neural rendering setup.

| File relative to `DLSS5IT.exe` | Purpose | Where to get it |
|---|---|---|
| `lens-nvngx.dll` | Adapter for neural rendering | Included in the DLSS5IT ZIP |
| `local\model\nvngx_dlssnr.dll` | Neural rendering model | [Your compatible community build](#add-your-own-dll) |
| `local\streamline-2.14.16\bin\x64\nvngx_dlssg.dll` | Optional NVIDIA frame generation | [NVIDIA Streamline SDK 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) |

1. Close DLSS5IT. From `streamline-sdk-v2.14.16.zip`, copy only the signed `bin\x64\nvngx_dlssg.dll` into the folder shown above. Leave the game directory untouched.
2. Restart DLSS5IT and open an output in Live. Under **Rendering → Frame generation**, choose **NVIDIA DLSS-G 2×**. Return focus to the game and compare with generation off.
3. Try **Adaptive MFG** or **Decoupled generation** separately. NVIDIA settings apply to the current session. If **DLSS-G unavailable** appears, hover over it for details. You can still select local interpolation.

**Which factors work?** The official DLL offered **2× on our RTX 4090**. A [separate SM86 test](docs/VALIDATION.md#finals-ngx) reached 6× in THE FINALS, with higher latency and visible distortion on jumps. Available factors depend on the GPU, driver and runtime. You supply the model and any optional frame generation DLLs separately.

**RTX 30 testing** remains experimental. An [RTX 3080 Laptop GPU passed fixed-factor tests](docs/VALIDATION.md#r3-3080) with a separate Streamline test kit. The Live path in 1.6 uses NGX textures and still needs verification on that machine. [Technical details](docs/DLSS-G.md).

## Capture and comparison

- **Direct GPU input** reads a shared texture from a compatible app or the optional [ReShade add-on for DirectX 11, DirectX 12 and Vulkan games](#game-capture). To try it without modifying a game, run **DLSS5IT-Source.exe**, choose **Track window → DLSS5IT Source** and start tracking. Press **G** in the source to switch sharing off and on. Watch the status bar switch between **Direct GPU** and **Windows capture**.
- **Compare passes in Live.** Turn on **Compare** to see how the picture changes between passes. Try the split view on a moving scene or freeze a frame to inspect a small detail. The [same controls](docs/STUDIO.md#comparer) work in the floating window, tracked window and full screen.

DLSS5IT opens directly in **Live**. Choose **Floating window → Open window**. A second window opens alongside the controls. Drag it over part of a game or video and compare the result with the original right next to it. Neural rendering runs in DLSS5IT. The default Windows capture path requires no changes to the game.

On **Windows 11 x64**, DLSS5IT should work with **GeForce RTX 40 Series and newer** GPUs. **RTX 30 Series** cards are also likely to work with the same model. So far, we've [verified rendering on an RTX 4090](docs/COMPATIBILITE.md#gpu).

## Get started on Windows

1. Download **DLSS5IT-1.6-windows-x64.zip** from the [1.6 release](https://github.com/therealshulgin/dlss5it/releases/tag/v1.6) and extract it to a writable folder. The ZIP includes Optical Flow, a sample GPU source and an optional ReShade add-on.
2. Place [your own compatible DLL](#add-your-own-dll) in `local\model\nvngx_dlssnr.dll` inside the extracted folder. Keep the included `lens-nvngx.dll` next to `DLSS5IT.exe`.
3. Open **DLSS5IT.exe** and try the [floating window](#floating-window). If Windows reports a missing MSVCP140 or VCRUNTIME140 file, install the [Microsoft Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).

**Missing a DLL?** The startup dialog lists missing files and their full paths. Restore `lens-nvngx.dll` from the matching ZIP and select **Retry**. If only `nvngx_dlssnr.dll` is missing, select **OK** to open the panel. You can add your model before starting neural rendering. The built-in frame generator uses local D3D12 interpolation and needs no extra DLL. For optional [NVIDIA frame generation](#nvidia-frame-generation), follow the separate setup above.

**Upgrading from 1.4.1 or earlier?** Close DLSS5IT and preserve the `local` folder, including your model, preferences and profiles. Extract the full ZIP so `DLSS5IT.exe` and `lens-nvngx.dll` come from the same build. For a separate install, copy your `local` folder to the new location. Version 1.6 keeps the 1.4 preferences format and reads earlier preferences.

## Live

### Floating window

Move the window by its title bar and resize it by the edges. The floating result stays above the controls even when you drag the panel underneath it. The overlay keeps showing the current source and leaves keyboard focus with the active app.

Use **Opacity** to blend the processed image with the original, or press **Ctrl + Alt + E** to switch between them. Once the window is in place, press **Ctrl + Alt + L** to lock it, hide the title bar and send clicks to the app underneath. Press the shortcut again to move or resize it.

To follow a moving or resizable game, select **Track window**, choose the **Source** and click **Start tracking**. Tracking pauses when the app is minimized or loses the foreground to another app. To cover the display, choose **Full screen → Go full screen**. The panel stays open. **Back** returns to the previous mode even while waiting for a source.

### Rendering and HUD protection

In all three modes, you can adjust **Passes** from **1 to 100** while capture is running. By default, each extra pass feeds the result back through the model, which can invent details and reduce the frame rate. Open **Model** to adjust intensity, tone and structure.

Toggle **NVIDIA Optical Flow**, **Temporal stabilization** and **HUD protection** independently. In the HUD editor, draw up to four regions to keep text, health bars or subtitles unchanged.

[![Live HUD editor with a protected area in the lower left, Optical Flow and temporal stabilization enabled](docs/images/hud-editor.png)](docs/images/hud-editor.png)

### Local and remote displays

Leave **Remote desktop** on for Moonlight, Parsec or screen sharing. This is the default. Floating and full-screen modes process one application at a time, prioritizing the window under the center. The rest stays transparent. Window capture can reveal parts of that application covered by other windows.

For the whole desktop on a local monitor, stop capture and turn **Remote desktop** off. Windows then excludes DLSS5IT from desktop capture to prevent feedback. This can hide the panel and output from a remote viewer. **Ctrl + Alt + X** stops capture and restores the panel.

## Build

The [Windows download](https://github.com/therealshulgin/dlss5it/releases/tag/v1.6) includes the app and the optional game add-on. Follow the steps below if you want to compile them yourself.

Use **PowerShell 7** with Git and **Visual Studio 2022** or its Build Tools. Install **Desktop development with C++**, the x64 MSVC toolchain, **C++ CMake tools for Windows** (CMake 3.24 or newer) and a Windows SDK that includes `fxc.exe`. The tested SDK is `10.0.26100.0`. CMake precompiles the [frame synthesis shader](src/synthesis.hlsl) and embeds it in the application. If the SDK is installed in a custom location, set `LENS_FXC` in the CMake cache to the full path of `fxc.exe`.

```powershell
git clone https://github.com/therealshulgin/dlss5it.git
Set-Location dlss5it
.\tools\get-ngx.ps1
.\tools\build.ps1 -Studio -Config Release
```

[The NGX setup script](tools/get-ngx.ps1) fetches pinned SDK headers and link libraries. [The build script](tools/build.ps1) prepares Dear ImGui, compiles the app and runs the CPU tests. These dependencies are verified locally under `local/`. You can build and run the tests without the model.

The Windows ZIP includes **support for NVIDIA frame generation**. To compile this option yourself, add `-DlssG` to the build command. The script runs [get-streamline.ps1](tools/get-streamline.ps1) to download and verify the pinned SDK under `local/`. To match the features in the release build, use `.\tools\build.ps1 -Studio -DlssG -Optical -ReShade -Vulkan` with the CUDA Toolkit installed.

**Optional NVIDIA Optical Flow** requires the CUDA Toolkit. With the toolkit installed, use the following build command to enable hardware motion estimation and run the GPU tests. Temporal stabilization and HUD protection also work without Optical Flow.

```powershell
.\tools\build.ps1 -Studio -Optical -Config Release -GpuTests
```

<a id="game-capture"></a>

### Direct GPU capture for games

The Windows ZIP includes an optional add-on in `ReShade\` for **64-bit DirectX 11, DirectX 12 and Vulkan games**. Use it only with games that explicitly allow ReShade and third-party add-ons. ReShade itself is a separate installation. Start with a windowed or borderless SDR game that already has **ReShade 6.8.0 with full add-on support** configured for that game. For games with anti-cheat or restrictions on add-ons, keep using Windows capture.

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

DLSS5IT 1.6 accepts compatible community builds of `nvngx_dlssnr.dll`. The [Windows ZIP](https://github.com/therealshulgin/dlss5it/releases/download/v1.6/DLSS5IT-1.6-windows-x64.zip) includes everything else needed for neural rendering on a supported setup.

1. Close DLSS5IT. Open `local\model\` in the extracted folder. For a source build, create that directory at the repository root if needed.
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

1. **Open a photo or a windowed game.** Choose **Live → Floating window → Open window**. Start at **1×** and **100%** scale.
2. **Compare the effect.** Center the floating window on the photo or game and press **Ctrl + Alt + E** to toggle processing. Try **3×** or **10×**. Each new frame starts a fresh sequence. **Live loop** carries feedback across frames.
3. **Return to your game.** Press **Ctrl + Alt + L** to lock the window. Press **Ctrl + Alt + X** when you want to stop capture.

**EN / FR** switches languages immediately. **Reset settings** restores the rendering, model and display defaults. It keeps saved profiles, language and the active capture.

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
2. Choose **Wipe** and adjust **Split**, or use **Side by side**. Switch to **Difference** and use **Amplify** to reveal subtle changes. Use the wheel over the preview to zoom up to **16×**. Click to center both views on the same detail or drag with the right mouse button to pan. **Fit image** restores the full frame.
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

DLSS5IT's original code is available under the [MIT License](LICENSE). The app includes [two MIT-licensed headers from MFG-Unlocker](third_party/MFG-Unlocker/README.md) by Michael Robles. Keep `LICENSE-MFG-Unlocker.txt` with the executable. Third-party SDKs, libraries and the user-supplied model remain subject to their own terms. This is an independent project with no NVIDIA affiliation.
