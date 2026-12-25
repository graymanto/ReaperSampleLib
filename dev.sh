#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

die() {
  printf '%s\n' "$*" >&2
  exit 1
}

show_help() {
  local description
  case "${1:-}" in
    "") cat <<'HELP'
Usage: ./dev.sh COMMAND

  build    Build the macOS extension in Release mode
  test     Build and run the standalone core tests
  deploy   Build and install the extension in REAPER's UserPlugins
  preview  Build and run the standalone UI preview (no REAPER needed)
  help     Show the command list or help for a command

Run ./dev.sh COMMAND --help for details.
HELP
      return ;;
    build) description='Build the macOS extension. Set REAPER_ARCH to arm64 or x86_64 to override the native architecture.' ;;
    test) description='Build and run the standalone core tests without REAPER.' ;;
    preview) description='Build and run the Browser in a standalone window with a stub host. Extra arguments go to the app: --size WxH, --snapshot FILE.png, --delay MS.' ;;
    deploy) description='Build and install the macOS extension to ~/Library/Application Support/REAPER/UserPlugins. Set REAPER_USER_PLUGINS_DIR for another profile or REAPER_ARCH for another architecture.' ;;
    help) description='Show the command list or help for COMMAND. Usage: ./dev.sh help [COMMAND]' ;;
    *) die "Unknown command: $1" ;;
  esac
  printf 'Usage: ./dev.sh %s\n%s\n' "$1" "$description"
}

build_extension() {
  [[ "$(uname -s)" == Darwin ]] || die 'The native extension currently targets macOS.'
  local native_arch
  native_arch=$(uname -m)
  local arch=${REAPER_ARCH:-$native_arch}
  case "$arch" in
    arm64|x86_64) ;;
    *) die 'REAPER_ARCH must be arm64 or x86_64.' ;;
  esac

  build_dir=build
  if [[ "$arch" != "$native_arch" ]]; then
    build_dir="build-$arch"
  fi
  cmake -S . -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES="$arch" -DSAMPLELIB_BUILD_EXTENSION=ON
  cmake --build "$build_dir" --config Release --target "${1:-reaper_samplelib}" --parallel
}

command=${1:-help}
case "$command" in
  -h|--help) show_help; exit 0 ;;
  help)
    [[ $# -le 2 ]] || die 'Usage: ./dev.sh help [COMMAND]'
    case "${2:-}" in
      -h|--help) show_help help ;;
      *) show_help "${2:-}" ;;
    esac
    exit 0 ;;
  build|test|deploy|preview) shift ;;
  *) die "Unknown command: $command" ;;
esac
if [[ $# -eq 1 && ($1 == --help || $1 == -h) ]]; then
  show_help "$command"
  exit 0
fi
[[ $# -eq 0 || $command == preview ]] || die "$command takes no arguments."

command -v cmake >/dev/null || die 'Install CMake 3.24 or newer and ensure it is on PATH.'
case "$command" in
  build) build_extension ;;
  test)
    cmake -S . -B build-core -DCMAKE_BUILD_TYPE=Release \
      -DSAMPLELIB_BUILD_EXTENSION=OFF -DBUILD_TESTING=ON
    cmake --build build-core --config Release --parallel
    ctest --test-dir build-core --build-config Release --output-on-failure
    ;;
  preview)
    build_extension samplelib_preview
    app="$build_dir/samplelib_preview_artefacts/Release/SampleLib Preview.app/Contents/MacOS/SampleLib Preview"
    [[ -x "$app" ]] || app="$build_dir/samplelib_preview_artefacts/SampleLib Preview.app/Contents/MacOS/SampleLib Preview"
    exec "$app" "$@"
    ;;
  deploy)
    build_extension
    destination=${REAPER_USER_PLUGINS_DIR:-"$HOME/Library/Application Support/REAPER/UserPlugins"}
    [[ "$destination" == /* ]] || destination="$PWD/$destination"
    plugin=reaper_samplelib.dylib
    artifact="$build_dir/$plugin"
    if grep -q '^CMAKE_CONFIGURATION_TYPES:[^=]*=.' "$build_dir/CMakeCache.txt"; then
      artifact="$build_dir/Release/$plugin"
    fi
    target="$destination/$plugin"
    mkdir -p -- "$destination"
    [[ ! -d "$target" ]] || die "Deployment target is a directory: $target"
    staged=$(mktemp "$destination/.reaper_samplelib-deploy.XXXXXX")
    trap 'rm -f -- "$staged"' EXIT
    cp -p -- "$artifact" "$staged"
    mv -f -- "$staged" "$target"
    printf 'Deployed %s\nRestart REAPER to load this build.\n' "$target"
    ;;
esac
