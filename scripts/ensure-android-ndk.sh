#!/usr/bin/env bash
set -euo pipefail

IMAGE="${1:?Usage: ensure-android-ndk.sh <builder-image>}"
EXPECTED_NDK="$(grep -E '^ARG ANDROID_NDK_VERSION=' docker/Dockerfile | head -n1 | cut -d= -f2 | tr -d ' \t\r\n')"
if [[ -z "$EXPECTED_NDK" ]]; then
  echo "::error::Could not determine ANDROID_NDK_VERSION from docker/Dockerfile" >&2
  exit 1
fi

if docker run --rm --platform linux/amd64 "$IMAGE" test -d "/opt/Android/Sdk/ndk/${EXPECTED_NDK}"; then
  echo "BUILDER_IMAGE=${IMAGE}"
  exit 0
fi

echo "::warning::Builder image ${IMAGE} lacks NDK ${EXPECTED_NDK}; installing NDK ${EXPECTED_NDK} locally..." >&2
LOCAL_IMAGE="kinetiqo/trainer-builder-multiplatform:local-ndk-${EXPECTED_NDK}"
docker rm -f kinetiqo-ndk-patch >/dev/null 2>&1 || true
docker run --name kinetiqo-ndk-patch --platform linux/amd64 "$IMAGE" \
  bash -euo pipefail -c "yes | sdkmanager --sdk_root=/opt/Android/Sdk --licenses >/dev/null || true; sdkmanager --sdk_root=/opt/Android/Sdk 'ndk;${EXPECTED_NDK}' && chmod -R a+rX '/opt/Android/Sdk/ndk/${EXPECTED_NDK}'" >&2
docker commit --change "ENV ANDROID_NDK_ROOT=/opt/Android/Sdk/ndk/${EXPECTED_NDK}" kinetiqo-ndk-patch "$LOCAL_IMAGE" >/dev/null
docker rm -f kinetiqo-ndk-patch >/dev/null 2>&1 || true
echo "BUILDER_IMAGE=${LOCAL_IMAGE}"
