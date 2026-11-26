#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="$ROOT_DIR/wasm/dist"
EMSDK_DIR="${EMSDK_DIR:-$HOME/emsdk}"

if ! command -v emcc >/dev/null 2>&1; then
  if [ -f "$EMSDK_DIR/emsdk_env.sh" ]; then
    # shellcheck disable=SC1090
    source "$EMSDK_DIR/emsdk_env.sh" >/dev/null
  fi
fi

if ! command -v emcc >/dev/null 2>&1; then
  echo "emcc not found. Install Emscripten or set EMSDK_DIR." >&2
  exit 1
fi

mkdir -p "$OUT_DIR"

emcc \
  "$ROOT_DIR/wasm/sid_wrapper.cpp" \
  "$ROOT_DIR/App/sid_engine.cpp" \
  "$ROOT_DIR"/ThirdParty/reSID/classic_0_16/*.cpp \
  -std=c++17 \
  -O3 \
  -I"$ROOT_DIR/App" \
  -I"$ROOT_DIR/Config" \
  -I"$ROOT_DIR/ThirdParty/reSID/classic_0_16" \
  -DVERSION=\"reSID\ 0.16\ goattracker-2.70-1\" \
  -sMODULARIZE=1 \
  -sEXPORT_ES6=1 \
  -sENVIRONMENT=web,worker \
  -sEXPORT_NAME=createSidModule \
  -sALLOW_MEMORY_GROWTH=0 \
  -sINITIAL_MEMORY=16777216 \
  -sMALLOC=emmalloc \
  -sFILESYSTEM=0 \
  -sNO_EXIT_RUNTIME=1 \
  -sDISABLE_EXCEPTION_CATCHING=1 \
  -sEXPORTED_FUNCTIONS=_malloc,_free,_sid_init,_sid_reset,_sid_write,_sid_clock,_sid_process,_sid_set_model,_sid_set_filter_mode,_sid_set_waveform_alternates,_sid_pending_writes,_sid_dropped_writes \
  -o "$OUT_DIR/sid-engine.js"

emcc \
  "$ROOT_DIR/wasm/sid_wrapper.cpp" \
  "$ROOT_DIR/App/sid_engine.cpp" \
  "$ROOT_DIR"/ThirdParty/reSID/classic_0_16/*.cpp \
  -std=c++17 \
  -O3 \
  -I"$ROOT_DIR/App" \
  -I"$ROOT_DIR/Config" \
  -I"$ROOT_DIR/ThirdParty/reSID/classic_0_16" \
  -DVERSION=\"reSID\ 0.16\ goattracker-2.70-1\" \
  -sMODULARIZE=0 \
  -sEXPORT_ES6=0 \
  -sENVIRONMENT=worker \
  -sEXPORT_NAME=createSidModule \
  -sSINGLE_FILE=1 \
  -sALLOW_MEMORY_GROWTH=0 \
  -sINITIAL_MEMORY=16777216 \
  -sMALLOC=emmalloc \
  -sFILESYSTEM=0 \
  -sNO_EXIT_RUNTIME=1 \
  -sDISABLE_EXCEPTION_CATCHING=1 \
  -sEXPORTED_FUNCTIONS=_malloc,_free,_sid_init,_sid_reset,_sid_write,_sid_clock,_sid_process,_sid_set_model,_sid_set_filter_mode,_sid_set_waveform_alternates,_sid_pending_writes,_sid_dropped_writes \
  --extern-post-js "$ROOT_DIR/web/worklet.js" \
  -o "$OUT_DIR/sid-worklet.js"
