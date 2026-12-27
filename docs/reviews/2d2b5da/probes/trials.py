"""Build four candidate edits only in the probe build directory. Never modify the checkout."""
from pathlib import Path
import sys

source = Path(sys.argv[1]).resolve() / 'src'
scratch = Path(sys.argv[2]).resolve()
scratch.mkdir(parents=True, exist_ok=False)

def experiment(filename, substitutions):
    text = (source / filename).read_text(encoding="utf-8")
    for old, new in substitutions:
        if text.count(old) != 1:
            raise RuntimeError(f"Expected one match in {filename}. Use the original revision 2d2b5da.")
        text = text.replace(old, new)
    (scratch / filename).write_text(text, encoding="utf-8")

experiment("studio.cpp", [
    # B1. The underlying half-rate and MFG paths are dormant in a loop.
    ("((a.halfRate || a.mfg!=1) && a.compareLive!=b.compareLive)",
     "(!a.liveLoop && (a.halfRate || a.mfg!=1) && a.compareLive!=b.compareLive)"),
    # R5. The worker is blocked until Reinitialize can be enqueued.
    ("if (state_.deviceLost && request.task!=Task::Reinitialize) return;",
     """if (state_.deviceLost) {
            if (request.task!=Task::Reinitialize) return;
            requests_.clear();
        }""")
])
# R3. 80% is a trial value for sustained GPU work, not a measured optimum.
experiment("adaptive_scale.hpp", [
    ("if (gpuMs<500) return;", "if (gpuMs<500 && gpuMs<.8*intervalMs) return;")
])
# R2. Carry the original FP16 correction through the high confidence region.
experiment("synthesis.cpp", [
    ("return saturate(fresh+confidence*clamp(residual,-bound,bound));",
     """float3 bounded=saturate(fresh+confidence*clamp(residual,-bound,bound));
    return lerp(bounded,prior+(fresh-base),smoothstep(.85,1.0,confidence));""")
])
