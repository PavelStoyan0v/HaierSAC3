#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="${HAIER_DOCKER_IMAGE:-haiersac3-idf:5.4.1}"
PORT="${SERIAL_PORT:-/dev/ttyACM0}"

ensure_image() {
    if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
        docker build -t "$IMAGE" "$ROOT_DIR"
    fi
}

run_in_container() {
    local tty_args=()
    if [ -t 0 ] && [ -t 1 ]; then
        tty_args=(-it)
    fi
    local dev_args=()
    if [ -e "$PORT" ]; then
        dev_args=(--device="$PORT:$PORT")
    fi
    docker run --rm "${tty_args[@]}" "${dev_args[@]}" \
        -v "$ROOT_DIR:/workspace" \
        -w /workspace \
        "$IMAGE" \
        bash -lc "$*"
}

cmd="${1:-shell}"
shift || true

case "$cmd" in
    image)
        docker build -t "$IMAGE" "$ROOT_DIR"
        ;;
    build)
        ensure_image
        run_in_container "bash scripts/build.sh"
        ;;
    flash)
        ensure_image
        run_in_container "idf.py -p $PORT flash"
        ;;
    relay-build)
        ensure_image
        run_in_container "cd tools/relay-test && idf.py set-target esp32c3 && idf.py build"
        ;;
    relay-flash)
        ensure_image
        run_in_container "cd tools/relay-test && idf.py -p $PORT flash"
        ;;
    shell)
        ensure_image
        run_in_container "exec bash"
        ;;
    exec)
        ensure_image
        run_in_container "$*"
        ;;
    *)
        echo "Usage: $0 {image|build|flash|relay-build|relay-flash|shell|exec <cmd>}" >&2
        exit 1
        ;;
esac
