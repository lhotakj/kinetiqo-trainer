#!/usr/bin/env bash
set -euo pipefail

kind="${1:?Missing artifact type}"
build_dir="${2:?Missing build directory}"
config="${3:?Missing build configuration}"
case "$kind" in
  apk)
    artifact="${build_dir}/android-build/kinetiqo-trainer.apk"
    ;;
  aab)
    variant=release
    if [[ "${config,,}" == "debug" ]]; then variant=debug; fi
    artifact="${build_dir}/android-build/build/outputs/bundle/${variant}/android-build-${variant}.aab"
    ;;
  *)
    echo "[ERROR] Unsupported Android artifact type: $kind" >&2
    exit 2
    ;;
esac

if [[ ! -f "$artifact" ]]; then
  echo "[ERROR] Android ${kind} output missing: $artifact" >&2
  exit 1
fi
printf '%s\n' "$artifact"
