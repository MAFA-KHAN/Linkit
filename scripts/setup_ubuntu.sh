#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

echo "=== LINKIT Ubuntu Setup ==="
sudo apt update
sudo apt install -y build-essential gcc make gdb valgrind git python3 python3-pip python3-venv

python3 -m venv .venv
source .venv/bin/activate
pip install --upgrade pip
pip install -r ai/requirements.txt

echo "=== Setup Complete. Activate venv with: source .venv/bin/activate ==="
