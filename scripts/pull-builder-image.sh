#!/usr/bin/env bash
set -euo pipefail

PLATFORM="${1:?Usage: pull-builder-image.sh <platform> <image>}"
IMAGE="${2:?Usage: pull-builder-image.sh <platform> <image>}"

for attempt in $(seq 1 40); do
  if docker pull --platform "$PLATFORM" "$IMAGE" >&2; then
    echo "BUILDER_IMAGE=${IMAGE}"
    exit 0
  fi
  echo "Builder image (${IMAGE}) not published yet (attempt ${attempt}/40); waiting 30 seconds..." >&2
  sleep 30
done

echo "::error::Builder image (${IMAGE}) was not available after 20 minutes." >&2
exit 1
