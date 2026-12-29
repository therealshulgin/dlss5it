"""Reproduce the CPU integration checks on a Windows checkout of f55fa91."""
import os
from pathlib import Path
import shutil
import subprocess

here = Path(__file__).resolve().parent
root = here.parents[4]
build = root / 'build' / 'review-f55-integration'
build.mkdir(parents=True, exist_ok=True)
cmake = shutil.which('cmake') or Path(os.environ['ProgramFiles(x86)']) / (
    'Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe')

for name, unit, first, last in [
    ('collect', 'studio', 387, 460), ('sample', 'studio', 1511, 1513),
    ('push', 'studio', 1532, 1533), ('p95', 'studio', 1541, 1543),
    ('decision', 'native_fg', 22, 57), ('prepare', 'native_fg', 173, 192),
    ('limit', 'texture_fg', 61, 61), ('select', 'gpu', 18, 45),
]:
    lines = (root / 'src' / (unit + '.cpp')).read_text(encoding='utf-8').splitlines(True)
    (build / (name + '.inc')).write_text(''.join(lines[first-1:last]), encoding='utf-8')

def run(*args):
    subprocess.run(args, cwd=build, check=True)

run(cmake, '-S', here, '-B', build, '-G', 'Visual Studio 17 2022', '-A', 'x64')
run(cmake, '--build', build, '--config', 'Release')
for mode in ('off', 'on'):
    run(build / 'Release' / (mode + '.exe'))
if (build / 'off.txt').read_bytes() != (build / 'on.txt').read_bytes():
    raise SystemExit('Preference mismatch')
print('Identical version 8 preference payloads with and without LENS_DLSSG')
