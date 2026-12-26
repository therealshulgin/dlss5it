<p align="center">
  <img src="assets/dlss5it.svg" width="82" height="82" alt="">
</p>

<h1 align="center">DLSS5IT</h1>

<p align="center">
  <strong>Apply DLSS 5 Neural Rendering to a Windows app, then see what happens on the next pass.</strong>
</p>

<p align="center">
  <a href="#build">Build</a> ·
  <a href="#add-your-own-dll">Bring your own DLL</a> ·
  <a href="#first-run">First run</a> ·
  <a href="#shortcuts">Shortcuts</a> ·
  <a href="docs/STUDIO.md">Guide en français</a>
</p>

![DLSS5IT Lab comparing the original Canal scene on the left with its tenth neural rendering pass on the right](docs/images/lab-canal.png)

*The built-in Canal scene after ten passes. Look at the windows, then the reflections. In Lab you can drag the divider and step back to see when the details started to change.*

**Live** puts a transparent, resizable window over a game, photo or video. **Lab** lets you freeze a frame, feed the output back into the model and compare individual passes. Both use the final pixels Windows can capture. DLSS5IT runs outside the game, with no access to its geometry, depth buffer or native motion vectors.

> [!IMPORTANT]
> This experimental build targets **Windows 11 x64 and a GeForce RTX 4090**. The [GPU selector](src/gpu.cpp) explicitly looks for `RTX 4090`. Neural rendering requires one specific, modified **`nvngx_dlssnr.dll`**. The repository and build scripts **do not include or download the model DLL**. [Check compatibility](#add-your-own-dll) before you build.

## Live

| Floating window | HUD protection |
|:---:|:---:|
| [![Live tab with the floating window controls, opacity and pass count](docs/images/live.png)](docs/images/live.png) | [![Live HUD editor with one protected region and motion controls enabled](docs/images/hud-editor.png)](docs/images/hud-editor.png) |
| Move the window by its title bar, resize it by the edges and blend the result with the original. | Draw up to four regions to keep text, health bars or subtitles unchanged. |

Choose a capture mode in **Live**.

- **Floating window** → **Open window** opens a second window and keeps the controls visible. Place it over a game, photo or video. No source picker is needed.
- **Track window** → choose a **Source** → **Start tracking** follows the app as it moves or resizes. Tracking pauses when the app is minimized or loses the foreground to another app.
- **Full screen** → **Go full screen** hides the panel. Press **Ctrl + Alt + L** to bring it back.

In all three modes, use **Rendering** to change the pass count from **1 to 100** while capture is running. You can toggle **NVIDIA Optical Flow** (optional build), **Temporal stabilization** and **HUD protection** independently. Open **Model** to adjust intensity, tone and structure.

Leave **Remote desktop** on for Moonlight, Parsec or screen sharing. This is the default. Floating and full-screen modes process one application at a time, prioritizing the window under the center. The rest stays transparent. Window capture can reveal parts of that application covered by other windows.

For the whole desktop on a local monitor, stop capture and turn **Remote desktop** off. Windows then excludes DLSS5IT from desktop capture to prevent feedback. This can hide the panel and output from a remote viewer. **Ctrl + Alt + X** stops capture and restores the panel.

## Build

Use **PowerShell 7** with Git and **Visual Studio 2022** or its Build Tools. Install **Desktop development with C++**, the x64 MSVC toolchain, **C++ CMake tools for Windows** (CMake 3.24 or newer) and a Windows SDK. The tested SDK is `10.0.26100.0`.

```powershell
git clone https://github.com/therealshulgin/dlss5it.git
Set-Location dlss5it
.\tools\get-ngx.ps1
.\tools\build.ps1 -Studio -Config Release
```

[The NGX setup script](tools/get-ngx.ps1) fetches pinned SDK headers and link libraries. [The build script](tools/build.ps1) prepares Dear ImGui, compiles the app and runs the CPU tests. These dependencies are verified locally under `local/`. You can build and run the tests without the model.

**Optional NVIDIA Optical Flow** requires the CUDA Toolkit. With the toolkit installed, use the following build command to enable hardware motion estimation and run the GPU tests. Temporal stabilization and HUD protection also work without Optical Flow.

```powershell
.\tools\build.ps1 -Studio -Optical -Config Release -GpuTests
```

## Add your own DLL

The [loader](src/model_file.cpp) accepts a single x64 build of `nvngx_dlssnr.dll` (file version `310.8.0.0`). Other files can have the same name and version. The **SHA-256 must match**.

> [!WARNING]
> The tested community build is modified. Windows reports an Authenticode `HashMismatch`. A matching SHA-256 identifies the exact file tested here. It cannot establish that the file is safe. Only use a copy you trust and are authorized to use.

1. From the repository root, create the private model directory.
   ```powershell
   New-Item -ItemType Directory -Force -Path .\local\model | Out-Null
   ```
2. Copy your own file to **`local\model\nvngx_dlssnr.dll`**. Keep the generated `lens-nvngx.dll` next to the executable. That file is the project's adapter.
3. Check the model before launching.
   ```powershell
   Get-FileHash -LiteralPath .\local\model\nvngx_dlssnr.dll -Algorithm SHA256
   ```

Compare the result with this SHA-256 value. Uppercase and lowercase letters are equivalent.

```text
8270b350cd82de5ce89806872cdd6b6a9249b80836b91bbeb3573470744cc206
```

If the digest differs, stop here. The loader will reject that file. Keep the model private and out of commits, release archives and issue attachments.

```text
dlss5it/
├── local/model/
│   └── nvngx_dlssnr.dll      Your private copy
└── build/Release-ON/Release/
    ├── DLSS5IT.exe           Desktop app
    └── lens-nvngx.dll        Built from this repository
```

## First run

Launch from the repository root. Opening the panel does not start desktop capture.

```powershell
.\build\Release-ON\Release\DLSS5IT.exe
```

1. **Check the model.** Open **Lab** and click **+ 1 pass** on the built-in Canal scene. Choose **Compare** and drag the divider. This exercises the model without capturing your desktop.
2. **Try the overlay.** Open a photo, then choose **Live → Floating window → Open window**. Start at **1×** and **100%** scale. Cover half of the photo and press **Ctrl + Alt + E** to compare.
3. **Explore repeated passes.** Try **3×** or **10×**. Each new live frame starts a fresh sequence. **Live loop** carries feedback across frames. Higher pass counts cost frames per second and can invent detail.
4. **Inspect a result.** Press **Ctrl + Alt + C** to bring the unprocessed frame into Lab. Use **Run**, **Loop** or **+ 1 pass**. Export a PNG and its settings before returning to Live.

**EN / FR** switches languages immediately. **Reset settings** restores the rendering, model and display defaults. It keeps saved profiles, language and Lab history. An active Lab series pauses and live capture continues.

## Shortcuts

| While capturing | Action |
|---|---|
| **Ctrl + Alt + X** | Stop capture and restore the panel |
| **Ctrl + Alt + E** | Toggle neural rendering |
| **Ctrl + Alt + Page Up / Page Down** | Add or remove one pass, from 1 to 100 |
| **Ctrl + Alt + L** | Lock or unlock the floating window, or toggle the panel in the other modes |
| **Ctrl + Alt + F** | Switch to full screen or return to the previous mode |
| **Ctrl + Alt + C** | Freeze the original frame in Lab |

## Experiments and limits

Windowed and borderless apps on a single SDR display are the tested setup. Exclusive full screen, HDR and mixed-DPI displays remain unverified. Protected content may appear black. Capturing a finished frame also means motion must be estimated and the model receives a constant depth value.

To compare four ten-pass series on the same scene, run the command below and open `comparaison.html` in the new `runs/lab-*` directory. Generated images, logs and local settings stay outside Git.

```powershell
.\tools\lab.ps1 -Scene canal -Passes 10
```

The engineering notes and measurement reports are in French.

| Topic | Documentation |
|---|---|
| Getting started | [User guide](docs/STUDIO.md) · [Compatibility](docs/COMPATIBILITE.md) · [Validation](docs/VALIDATION.md) |
| Image experiments | [Visual drift up to 200 passes](docs/DERIVES.md) · [Test images](docs/CORPUS.md) · [Command-line lab](docs/BANC.md) |
| Motion and timing | [Optical Flow](docs/OPTICAL-FLOW.md) · [Motion estimation](docs/MOUVEMENT.md) · [Latency](docs/LATENCE.md) · [Performance](docs/PERFORMANCES.md) |
| Internals | [Architecture](docs/TECHNIQUE.md) · [Test sources](docs/SOURCES.md) · [Roadmap](ROADMAP.md) · [Test plan](docs/PLAN-V1.md) |

## License

DLSS5IT's original code is available under the [MIT License](LICENSE). Third-party SDKs, libraries and the user-supplied model remain subject to their own terms. This is an independent project with no NVIDIA affiliation.
