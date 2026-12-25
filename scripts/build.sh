#!/usr/bin/env bash
# Offline Linux product build. Edit defaults here or override them per invocation.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOOLCHAIN_FILE="${TOOLCHAIN_FILE:-${CMAKE_TOOLCHAIN_FILE:-}}"
BUILD_DIR="${BUILD_DIR:-}"
INSTALL_DIR="${INSTALL_DIR:-}"
BUILD_TYPE="${BUILD_TYPE:-Release}"
IBCS_DEPS_PREFIX="${IBCS_DEPS_PREFIX:-}"
JOBS="${JOBS:-${CMAKE_BUILD_PARALLEL_LEVEL:-4}}"
sdk=0

usage() {
    cat <<'EOF'
Usage: scripts/build.sh [options]
  --toolchain FILE   BSP CMake toolchain (TOOLCHAIN_FILE, default native)
  --build-dir DIR    Build tree (BUILD_DIR, default build/native or build/target)
  --install-dir DIR  Installation prefix (INSTALL_DIR, default BUILD_DIR/install)
  --build-type TYPE  CMake build type (BUILD_TYPE, default Release)
  --deps-prefix DIR  Local target dependencies (IBCS_DEPS_PREFIX, default bundled)
  --jobs N, -j N     Parallel jobs (JOBS, default 4)
  --sdk              Include ZeroMQ runtime, example sources, docs and licenses
  --help, -h         Show help and exit
Use a fresh build directory for a different compiler, sysroot or target ABI.
EOF
}

fail() {
    echo "build.sh: $*" >&2
    exit 2
}

while (($#)); do
    case "$1" in
        -h|--help) usage; exit 0 ;;
        --sdk) sdk=1; shift; continue ;;
        --toolchain|--build-dir|--install-dir|--build-type|--deps-prefix|--jobs|-j)
            [[ -n "${2:-}" && "$2" != -* ]] || fail "$1 requires a value"
            ;;
        *) fail "unknown option $1 (use --help)" ;;
    esac
    case "$1" in
        --toolchain) TOOLCHAIN_FILE="$2" ;;
        --build-dir) BUILD_DIR="$2" ;;
        --install-dir) INSTALL_DIR="$2" ;;
        --build-type) BUILD_TYPE="$2" ;;
        --deps-prefix) IBCS_DEPS_PREFIX="$2" ;;
        --jobs|-j) JOBS="$2" ;;
    esac
    shift 2
done

[[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || fail "jobs must be a positive integer"
mode=native
toolchain=()
if [[ -n "$TOOLCHAIN_FILE" ]]; then
    [[ -f "$TOOLCHAIN_FILE" ]] || fail "missing toolchain: $TOOLCHAIN_FILE"
    TOOLCHAIN_FILE="$(realpath "$TOOLCHAIN_FILE")"
    toolchain+=("-DCMAKE_TOOLCHAIN_FILE=$TOOLCHAIN_FILE")
    mode=target
fi
if [[ -n "$IBCS_DEPS_PREFIX" ]]; then
    [[ -d "$IBCS_DEPS_PREFIX" ]] || fail "missing dependencies: $IBCS_DEPS_PREFIX"
    IBCS_DEPS_PREFIX="$(realpath "$IBCS_DEPS_PREFIX")"
fi
BUILD_DIR="$(realpath -m "${BUILD_DIR:-$ROOT/build/$mode}")"
INSTALL_DIR="$(realpath -m "${INSTALL_DIR:-$BUILD_DIR/install}")"
[[ "$ROOT" != "$BUILD_DIR" && "$ROOT" != "$INSTALL_DIR" ]] ||
    fail "use out-of-source build and install directories"
[[ "$BUILD_DIR" != "$INSTALL_DIR" ]] || fail "use a separate installation prefix"
if [[ -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    cached="$(sed -n 's/^CMAKE_TOOLCHAIN_FILE:[^=]*=//p' "$BUILD_DIR/CMakeCache.txt")"
    [[ "$cached" == "$TOOLCHAIN_FILE" ]] || fail "toolchain changed, use a new --build-dir"
fi

# Limit the nested offline dependency builds during configuration as well.
export CMAKE_BUILD_PARALLEL_LEVEL="$JOBS"
cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja "${toolchain[@]}" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DCMAKE_INSTALL_PREFIX="$INSTALL_DIR" \
    -DIBCS_DEPS_PREFIX="$IBCS_DEPS_PREFIX"
cmake --build "$BUILD_DIR"
cmake --install "$BUILD_DIR"
if ((sdk)); then
    cmake --install "$BUILD_DIR" --component SDK
fi
