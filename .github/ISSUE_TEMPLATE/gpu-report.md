---
name: GPU compatibility report
about: Share a working setup, a limitation or a reproducible problem on your PC
title: "[GPU] "
---

<!-- One setup per report. Skip unknown fields. Reports of working configurations are welcome.
Do not attach DLLs, raw logs, personal paths, account names or unredacted desktop captures. -->

## Result

- What worked and what failed? Include any on-screen error, with personal details removed.
- DLSS5IT version and source (release ZIP or custom build)
- Game, app or DLSS5IT-Source demo and steps to reproduce

## Hardware

- GPU model, VRAM and driver version
- Windows version, display resolution, refresh rate and SDR or HDR
- Desktop or laptop, local screen or remote session
- If applicable, which GPU runs the app, game and display?

## Settings

- Floating window, Track window or Full screen
- Active capture path shown in Live (Windows capture, Direct GPU or DXGI desktop)
- If available, adaptive cadence, calibration, effective scale and model update interval
- Model version if known, scale, pass count and decoupled rendering
- If using Motion priority, selected maximum and actual correction passes during movement
- Frame generation off, AMD FSR 3.1, NVIDIA DLSS-G or Local GPU (older or custom builds). Include the requested and active factors.
- Upscaling (Original detail, called GPU bilinear in 1.7, or DLSS Super Resolution), internal resolution and output resolution
- Network (Full or Fast), if Live shows this choice
- Automatic HUD protection, manual regions and temporal stabilization settings
- Optional features or community extensions in use

## Optional performance comparison

Compare the same scene with the effect off, then with one pass and generation off.
If available, try generation separately. Note the source FPS, GPU time and submission
rate from Live. Include the timing interval and tool for any latency measurement.
A DXGI submission count alone cannot confirm how many different images reached the display.
