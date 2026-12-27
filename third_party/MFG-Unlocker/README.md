# MFG-Unlocker integration

These two unmodified C++ headers come from [dashdogy/MFG-Unlocker v1.8.2](https://github.com/dashdogy/MFG-Unlocker/tree/v1.8.2/source/native/xess). See the [MIT license](LICENSE) from the same tag.

- [xefg_dynamic_count.h](https://github.com/dashdogy/MFG-Unlocker/blob/v1.8.2/source/native/xess/xefg_dynamic_count.h) selects the number of intermediate frames in Auto mode.
- [cadence_stats.h](https://github.com/dashdogy/MFG-Unlocker/blob/v1.8.2/source/native/xess/cadence_stats.h) summarizes intervals between successful submissions.

DLSS5IT supplies its own motion estimation, interpolation shader and DXGI presentation. These policies have no GPU runtime dependency. No game hooks, vendor generators, model weights or binaries from MFG-Unlocker are bundled.
