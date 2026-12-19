#!/usr/bin/env bash
# ==============================================================================
# setup_external.sh — Automated Bootstrapper for Ubuntu 26.04 LTS / 24.04 LTS
# Sets up system dependencies, generates OpenGL 4.5 Core GLAD loader, and
# fetches single-header Nuklear + Nuklear GLFW GL4 implementation headers.
# ==============================================================================
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EXT_DIR="${PROJECT_ROOT}/external"

echo "[1/4] Checking Ubuntu build dependencies (GLFW3, Mesa/NVIDIA GL dev, Python3)..."
if command -v apt-get &>/dev/null; then
    sudo apt-get update -qq
    sudo apt-get install -y --no-install-recommends \
        build-essential cmake pkg-config git curl \
        libglfw3-dev libgl1-mesa-dev libxrandr-dev libxinerama-dev \
        libxcursor-dev libxi-dev python3-pip python3-jinja2
fi

mkdir -p "${EXT_DIR}/glad/include/glad" "${EXT_DIR}/glad/include/KHR" "${EXT_DIR}/glad/src"

echo "[2/4] Generating OpenGL 4.5 Core + GL_NVX_gpu_memory_info loader via glad..."
if ! command -v glad &>/dev/null; then
    python3 -m pip install --quiet glad
fi

if command -v glad &>/dev/null; then
    glad --profile=core \
         --api="gl=4.5" \
         --extensions="GL_NVX_gpu_memory_info,GL_ARB_compute_shader,GL_ARB_shader_image_load_store,GL_ARB_direct_state_access" \
         --generator=c \
         --spec=gl \
         --out-path="${EXT_DIR}/glad"
else
    echo "Warning: python3-glad CLI not in PATH; using pre-bundled GLAD 4.5 headers in external/glad/."
fi

echo "[3/4] Fetching single-header Nuklear immediate-mode GUI (nuklear.h)..."
NUKLEAR_COMMIT="master"
curl -fsSL "https://raw.githubusercontent.com/Immediate-Mode-UI/Nuklear/${NUKLEAR_COMMIT}/nuklear.h" \
    -o "${EXT_DIR}/nuklear.h"

echo "[4/4] Configuring & building BlackHoleSim in Release mode (-O3 -march=native)..."
mkdir -p "${PROJECT_ROOT}/build"
cd "${PROJECT_ROOT}/build"
cmake -DCMAKE_BUILD_TYPE=Release ..
cmake --build . -j"$(nproc)"

echo "=============================================================================="
echo " Build Complete! Run on your NVIDIA RTX 3050 Laptop GPU with:"
echo "   __NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia ./build/BlackHoleSim"
echo "=============================================================================="
