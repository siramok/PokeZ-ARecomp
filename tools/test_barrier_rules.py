#!/usr/bin/env python3
"""Which barriers are needed (tools/test_barrier_rules.c): no game files, no window."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = str(Path(directory) / ('barrier.exe' if os.name == 'nt' else 'barrier'))
    subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', '-Iruntime', 'tools/test_barrier_rules.c', '-o', exe], cwd=root, check=True)
    subprocess.run([exe], check=True)
