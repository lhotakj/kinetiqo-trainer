#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "Usage: $0 <install-root>" >&2
  exit 2
fi

readonly version="3.5.10"
readonly archive="openssl-${version}.tar.gz"
readonly checksum="809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03"
readonly work_dir="$(mktemp -d)"
readonly install_root="$1"
trap 'rm -rf "$work_dir"' EXIT

: "${ANDROID_NDK_ROOT:?ANDROID_NDK_ROOT must point to the Android NDK}"
readonly host_tag="linux-x86_64"
export PATH="${ANDROID_NDK_ROOT}/toolchains/llvm/prebuilt/${host_tag}/bin:${PATH}"

curl --fail --location --retry 3 \
  "https://github.com/openssl/openssl/releases/download/openssl-${version}/${archive}" \
  --output "${work_dir}/${archive}"
echo "${checksum}  ${work_dir}/${archive}" | sha256sum --check --status
tar -xzf "${work_dir}/${archive}" -C "$work_dir"

for entry in \
  "armeabi-v7a:android-arm" \
  "arm64-v8a:android-arm64" \
  "x86:android-x86" \
  "x86_64:android-x86_64"; do
  abi="${entry%%:*}"
  target="${entry#*:}"
  prefix="${install_root}/${abi}"
  build_dir="${work_dir}/build-${abi}"
  cp -a "${work_dir}/openssl-${version}" "$build_dir"
  (
    cd "$build_dir"
    ./Configure "$target" -D__ANDROID_API__=28 no-shared no-tests \
      --prefix="$prefix" --openssldir="${prefix}/ssl"
    make -j"${OPENSSL_BUILD_JOBS:-2}"
    make install_sw
  )
done

for abi in armeabi-v7a arm64-v8a x86 x86_64; do
  test -s "${install_root}/${abi}/include/openssl/evp.h"
  test -s "${install_root}/${abi}/lib/libcrypto.a"
done

echo "Built OpenSSL ${version} static libraries for Android ABIs."
