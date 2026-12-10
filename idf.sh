#!/usr/bin/env bash
#
# Run ESP-IDF's idf.py (or any command) inside the pinned ESP-IDF container.
# The same script builds locally (podman) and in CI (docker). See CLAUDE.md § Build / flash.
#
#   ./idf.sh build
#   ./idf.sh -p /dev/ttyUSB0 flash monitor
#   ./idf.sh menuconfig
#   ./idf.sh exec esptool.py version
#
set -euo pipefail

IDF_IMAGE="docker.io/espressif/idf:v5.2.2"

usage() {
    cat >&2 <<'EOF'
usage: ./idf.sh <idf.py args...>          e.g. build | -p /dev/ttyUSB0 flash monitor | menuconfig
       ./idf.sh exec <command> [args...]  run any command in the same container (esptool.py, git, bash, ...)

environment:
  IDF_CONTAINER_ENGINE  podman (default) or docker
  ESPPORT               serial port for flash/monitor (default /dev/ttyUSB0); -p/--port overrides it
EOF
    exit 2
}

[ $# -gt 0 ] || usage

root=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
engine=${IDF_CONTAINER_ENGINE:-podman}

# The board is needed for a flashing subcommand (any whole argument ending in "flash":
# flash, app-flash, erase-flash, esptool's write_flash ...), for monitor, or when a port
# is given explicitly. File names such as foo-flash.bin and options such as --flash_size
# don't count, so building and packaging work with nothing plugged in.
port_arg=""
needs_port=0
prev=""
for arg in "$@"; do
    case "$prev" in
    -p | --port)
        port_arg=$arg
        needs_port=1
        ;;
    esac
    case "$arg" in
    *flash | monitor) needs_port=1 ;;
    --port=*)
        port_arg=${arg#--port=}
        needs_port=1
        ;;
    esac
    prev=$arg
done

run=("$engine" run --rm -i)
if [ -t 0 ] && [ -t 1 ]; then
    run+=(-t)
fi

# Same path inside and out, so paths git and CMake record mean the same thing on both sides.
run+=(-v "$root:$root" -w "$root")

# A worktree's .git file points into the main repository's git dir; mount that too.
common=$(git -C "$root" rev-parse --path-format=absolute --git-common-dir 2>/dev/null || true)
if [ -n "$common" ]; then
    case "$common/" in
    "$root"/*) ;;
    *) run+=(-v "$common:$common") ;;
    esac
fi

# ESP-IDF 5.2.2's component manager writes the managed-component list from a Python set, so
# without a fixed hash seed every configure can reorder components, rewriting sdkconfig's
# menu order (and the link order). Seed 0 reproduces the committed sdkconfig.
run+=(-e PYTHONHASHSEED=0)

if [ "$needs_port" -eq 1 ]; then
    port=${port_arg:-${ESPPORT:-/dev/ttyUSB0}}
    if [ ! -c "$port" ]; then
        echo "idf.sh: serial port $port not found; plug in the Screen or set ESPPORT (e.g. ESPPORT=/dev/ttyACM0)" >&2
        exit 2
    fi
    run+=(--device "$port" -e "ESPPORT=$port")
    # Rootless podman: keep the host user's dialout membership for the device.
    if [ "$(basename "$engine")" = "podman" ]; then
        run+=(--group-add keep-groups)
    fi
fi

# The container's entry, in place of the image's own:
# - The bind mount's owner can differ from the container user (rootful docker in CI), and git
#   then refuses the repo, so the version falls back to -dev.0. The image's git (2.34) honors
#   safe.directory only from system or global config, not -c or GIT_CONFIG_COUNT, so mark the
#   repo safe in a throwaway global config.
# - The image's entrypoint sources export.sh, which prints its banner on stdout. Source it with
#   that output on stderr, so stdout carries only the command's output and $(./idf.sh exec …)
#   works in scripts.
entry='printf "[safe]\n\tdirectory = *\n" > /tmp/idf-sh.gitconfig && export GIT_CONFIG_GLOBAL=/tmp/idf-sh.gitconfig'
entry+=' && . "$IDF_PATH/export.sh" >&2 && exec "$@"'
run+=(-e IDF_EXPORT_QUIET=1 --entrypoint bash "$IDF_IMAGE" -c "$entry" idf.sh)
if [ "$1" = "exec" ]; then
    shift
    [ $# -gt 0 ] || usage
    run+=("$@")
else
    run+=(idf.py "$@")
fi

exec "${run[@]}"
