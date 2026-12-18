#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
# Optional Linux-only path; Windows users use web/start.ps1.
# Install Pillow==11.1.0 and numpy==2.3.5 in your Python environment first.
python3 examples/onnxruntime/download.py
bash examples/onnxruntime/build.sh
python3 -c 'import PIL,numpy; print(PIL.__version__,numpy.__version__)'
printf '%s\n' 'Ready: python3 examples/onnxruntime/web/server.py'
