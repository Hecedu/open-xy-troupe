"""Run machine-owned Python checks without a device or private fixtures."""
from pathlib import Path
import subprocess
import sys

from support import run_cpp

TESTS = Path(__file__).resolve().parent
for tool in ('spectral', 'breath'):
    print('Checking ' + tool + ' data regeneration', flush=True)
    subprocess.run([sys.executable, str(TESTS.parent / ('tools/generate_' + tool + '.py')), '--check'], check=True)
for name in ('fidelity', 'roster'):
    print('Checking ' + name, flush=True)
    subprocess.run([sys.executable, str(TESTS / (name + '.py'))], check=True)
for name in ('spectral', 'polyphony', 'handoffs', 'prepared_cache', 'choir', 'unchanged', 'carousel'):
    print('Checking ' + name + ' under ASan/UBSan', flush=True)
    run_cpp(name, sanitize=True)
print('PASS: Troupe spectral data, sound fidelity, roster, artwork and sanitized render and carousel checks.')
