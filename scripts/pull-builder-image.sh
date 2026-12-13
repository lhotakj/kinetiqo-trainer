#!/usr/bin/env bash
set -euo pipefail

PLATFORM="${1:?Usage: pull-builder-image.sh <platform> <tag> [ghcr-owner]}"
TAG="${2:?Usage: pull-builder-image.sh <platform> <tag> [ghcr-owner]}"
OWNER="${3:-}"

PRIMARY="kinetiqo/trainer-builder-qt6:${TAG}"
GHCR=""
if [[ -n "$OWNER" ]]; then
  OWNER_LC="$(printf '%s' "$OWNER" | tr '[:upper:]' '[:lower:]')"
  GHCR="ghcr.io/${OWNER_LC}/trainer-builder-qt6:${TAG}"
fi

if [[ -n "$GHCR" && -n "${GITHUB_TOKEN:-}" ]]; then
  echo "$GITHUB_TOKEN" | docker login ghcr.io -u "${GITHUB_ACTOR:-x-access-token}" --password-stdin >/dev/null 2>&1 || true
fi

for attempt in $(seq 1 40); do
  if [[ -n "$GHCR" ]] && docker pull --platform "$PLATFORM" "$GHCR" >&2; then
    echo "BUILDER_IMAGE=${GHCR}"
    exit 0
  fi
  if docker pull --platform "$PLATFORM" "$PRIMARY" >&2; then
    echo "BUILDER_IMAGE=${PRIMARY}"
    exit 0
  fi
  echo "Builder image not published yet (attempt ${attempt}/40); waiting 30 seconds..." >&2
  sleep 30
done

echo "::error::Builder image (${GHCR:-$PRIMARY} or ${PRIMARY}) was not available after 20 minutes." >&2
exit 1
