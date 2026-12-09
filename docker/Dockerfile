# syntax=docker/dockerfile:1.7
# Kinetiqo Trainer Linux builder v3. Multi-architecture Ubuntu 24.04 image with Qt 6.12.1.
# Rust, Qt, native dependencies and AppImage tooling are installed once here;
# application workflows should not apt-install or download build tools.
ARG UBUNTU_VERSION=24.04
FROM ubuntu:${UBUNTU_VERSION}

ARG DEBIAN_FRONTEND=noninteractive
ARG TARGETARCH
ARG RUST_TOOLCHAIN=1.100.1
ARG QT_VERSION=6.12.1
ARG AQTINSTALL_REF=4c759852b1108cc801d8e24979136b895b5155d4
ARG LINUXDEPLOY_X64_SHA256=36afdc02a991409fc418c110ecc23b1d0e89b792b437551d64a165c585efb0a1
ARG LINUXDEPLOY_ARM64_SHA256=25703f02796c400e02126d3caa844048f6bc9701e38a723e3f2644346ecec287
ARG LINUXDEPLOY_QT_X64_SHA256=cfc1055b2b9dbc08412b579f20990b7b41a17b61beaa5847dc9477c96c9e9617
ARG LINUXDEPLOY_QT_ARM64_SHA256=d5b5a9020065cefda8c7af7c9500f686b23640eac50c88201a81752c6ee2e49c
ARG LINUXDEPLOY_APPIMAGE_X64_SHA256=31e9f25d8f6169cd27cf443facf36232f95a47dd890b007adcda375cacc1b098
ARG LINUXDEPLOY_APPIMAGE_ARM64_SHA256=158b3310cc30fbebd934accc0d14a4975125882ad45a52623b7d8bccb0be7d7d

LABEL org.opencontainers.image.title="Kinetiqo Trainer Linux Builder v3" \
      org.opencontainers.image.description="Ubuntu 24.04 multi-architecture Qt 6.12.1, Rust and AppImage build environment" \
      org.opencontainers.image.version="3"

SHELL ["/bin/bash", "-o", "pipefail", "-c"]

COPY docker/apt-packages.txt /tmp/apt-packages.txt
RUN --mount=type=cache,target=/var/cache/apt,sharing=locked \
    --mount=type=cache,target=/var/lib/apt/lists,sharing=locked \
    apt-get update \
    && grep -Ev '^[[:space:]]*(#|$)' /tmp/apt-packages.txt | xargs -r apt-get install -y --no-install-recommends \
    && rm -f /tmp/apt-packages.txt

# Install the same official Qt release on both native architectures. Qt 6.7+
# provides Linux ARM64 desktop binaries; aqtinstall selects the matching host
# and archive architecture so x64 and ARM64 do not fall back to distro Qt.
RUN python3 -m venv /opt/aqt-venv \
    && /opt/aqt-venv/bin/pip install --no-cache-dir "git+https://github.com/miurahr/aqtinstall.git@${AQTINSTALL_REF}" \
    && case "${TARGETARCH}" in \
      amd64) qt_host=linux; qt_arch=linux_gcc_64; qt_dir=gcc_64;; \
      arm64) qt_host=linux_arm64; qt_arch=linux_gcc_arm64; qt_dir=gcc_arm64;; \
      *) echo "Unsupported TARGETARCH for Qt: ${TARGETARCH}" >&2; exit 1;; \
    esac \
    && /opt/aqt-venv/bin/aqt install-qt "${qt_host}" desktop "${QT_VERSION}" "${qt_arch}" -m qtconnectivity --outputdir /opt/Qt \
    && qt_install_dir="$(find "/opt/Qt/${QT_VERSION}" -mindepth 1 -maxdepth 1 -type d -print -quit)" \
    && test -n "${qt_install_dir}" \
    && ln -s "${qt_install_dir}" /opt/Qt/current \
    && find /opt/Qt/current/plugins/sqldrivers -maxdepth 1 -type f -name 'libqsql*.so' ! -name 'libqsqlite.so' -delete \
    && test -f /opt/Qt/current/plugins/sqldrivers/libqsqlite.so \
    && ln -s /opt/Qt/current/bin/qmake /usr/local/bin/qmake6 \
    && /opt/Qt/current/bin/qmake -query QT_VERSION | grep -Fx "${QT_VERSION}"

# Install one Rust toolchain for both native architectures. Cargo's registry
# and compilation caches remain writable in each container's HOME.
ENV RUSTUP_HOME=/opt/rustup \
    CARGO_HOME=/usr/local/cargo \
    PATH=/usr/local/cargo/bin:/opt/kinetiqo-tools/bin:$PATH
RUN curl --proto '=https' --tlsv1.2 -fsSL https://sh.rustup.rs -o /tmp/rustup-init.sh \
    && sh /tmp/rustup-init.sh -y --no-modify-path --profile minimal --default-toolchain "${RUST_TOOLCHAIN}" \
    && rm -f /tmp/rustup-init.sh \
    && rustup --version \
    && rustc --version \
    && cargo --version

# Download and verify architecture-matched AppImage tools at image-build time.
# The continuous release assets are checksum-pinned to the versions validated
# by the existing application packaging workflow.
RUN mkdir -p /opt/kinetiqo-tools/bin /tmp/linuxdeploy-download \
    && case "${TARGETARCH}" in \
      amd64) suffix=x86_64; linuxdeploy_sha="${LINUXDEPLOY_X64_SHA256}"; qt_sha="${LINUXDEPLOY_QT_X64_SHA256}"; appimage_sha="${LINUXDEPLOY_APPIMAGE_X64_SHA256}";; \
      arm64) suffix=aarch64; linuxdeploy_sha="${LINUXDEPLOY_ARM64_SHA256}"; qt_sha="${LINUXDEPLOY_QT_ARM64_SHA256}"; appimage_sha="${LINUXDEPLOY_APPIMAGE_ARM64_SHA256}";; \
      *) echo "Unsupported TARGETARCH: ${TARGETARCH}" >&2; exit 1;; \
    esac \
    && curl -fL --retry 3 "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-${suffix}.AppImage" -o /tmp/linuxdeploy-download/linuxdeploy \
    && curl -fL --retry 3 "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-${suffix}.AppImage" -o /tmp/linuxdeploy-download/linuxdeploy-plugin-qt \
    && curl -fL --retry 3 "https://github.com/linuxdeploy/linuxdeploy-plugin-appimage/releases/download/continuous/linuxdeploy-plugin-appimage-${suffix}.AppImage" -o /tmp/linuxdeploy-download/linuxdeploy-plugin-appimage \
    && printf '%s  %s\n' "${linuxdeploy_sha}" /tmp/linuxdeploy-download/linuxdeploy "${qt_sha}" /tmp/linuxdeploy-download/linuxdeploy-plugin-qt "${appimage_sha}" /tmp/linuxdeploy-download/linuxdeploy-plugin-appimage | sha256sum -c - \
    && chmod +x /tmp/linuxdeploy-download/* \
    && if [[ "${TARGETARCH}" == "arm64" ]]; then \
         for tool in /tmp/linuxdeploy-download/*; do \
           marker="$(od -An -tx1 -j8 -N3 "$tool" | tr -d '[:space:]')"; \
           if [[ "$marker" == "414902" ]]; then printf '\\0\\0\\0' | dd of="$tool" bs=1 seek=8 conv=notrunc status=none; fi; \
         done; \
       fi \
    && install -m 0755 /tmp/linuxdeploy-download/linuxdeploy /opt/kinetiqo-tools/bin/linuxdeploy \
    && install -m 0755 /tmp/linuxdeploy-download/linuxdeploy-plugin-qt /opt/kinetiqo-tools/bin/linuxdeploy-plugin-qt \
    && install -m 0755 /tmp/linuxdeploy-download/linuxdeploy-plugin-appimage /opt/kinetiqo-tools/bin/linuxdeploy-plugin-appimage \
    && rm -rf /tmp/linuxdeploy-download

ENV CC=gcc \
    CXX=g++ \
    QT_ROOT_DIR=/opt/Qt/current \
    CMAKE_PREFIX_PATH=/opt/Qt/current \
    PATH=/opt/Qt/current/bin:/tmp/cargo/bin:/usr/local/cargo/bin:/opt/kinetiqo-tools/bin:$PATH \
    CARGO_HOME=/tmp/cargo \
    CCACHE_DIR=/workspace/.cache/ccache \
    APPIMAGE_EXTRACT_AND_RUN=1

# Fail the image build if a required compiler, Qt module or packaging binary
# is missing. Runtime smoke checks are repeated by build-and-publish.yml.
COPY docker/verify-builder.sh /usr/local/bin/verify-builder
RUN chmod 0755 /usr/local/bin/verify-builder \
    && test -x /opt/kinetiqo-tools/bin/linuxdeploy \
    && test -x /opt/kinetiqo-tools/bin/linuxdeploy-plugin-qt \
    && test -x /opt/kinetiqo-tools/bin/linuxdeploy-plugin-appimage \
    && command -v cargo >/dev/null \
    && command -v rustc >/dev/null \
    && command -v cmake >/dev/null \
    && command -v ninja >/dev/null \
    && command -v file >/dev/null \
    && qmake6 -query QT_VERSION | grep -Fx "${QT_VERSION}" \
    && test -f /opt/Qt/current/lib/cmake/Qt6/Qt6Config.cmake \
    && cmake --version | head -n1

WORKDIR /workspace
CMD ["bash"]
