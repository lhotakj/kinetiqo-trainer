# syntax=docker/dockerfile:1.7
# Multi-architecture Ubuntu 24.04 builder. BuildKit cache mounts keep apt
# metadata and package downloads out of the final image layers.
ARG UBUNTU_VERSION=24.04
FROM ubuntu:${UBUNTU_VERSION}

ARG DEBIAN_FRONTEND=noninteractive
ARG VCPKG_COMMIT=2025.01.13
ARG BUILDER_IMAGE_PURPOSE="Kinetiqo Trainer Qt 6 Linux builder"
LABEL org.opencontainers.image.title="Kinetiqo Trainer Qt 6 Builder" \
      org.opencontainers.image.description="${BUILDER_IMAGE_PURPOSE}"

SHELL ["/bin/bash", "-o", "pipefail", "-c"]

RUN --mount=type=cache,target=/var/cache/apt,sharing=locked \
    --mount=type=cache,target=/var/lib/apt/lists,sharing=locked \
    apt-get update && apt-get install -y --no-install-recommends \
      build-essential gcc g++ gdb \
      cmake ninja-build ccache pkg-config \
      git curl zip unzip tar \
      python3 python3-pip python3-venv \
      ca-certificates \
      qt6-base-dev qt6-base-dev-tools \
      qt6-tools-dev qt6-tools-dev-tools \
      qt6-connectivity-dev \
      libqt6charts6-dev \
      libgl1-mesa-dev libegl1-mesa-dev \
      libxkbcommon-dev libxkbcommon-x11-0 \
      libxcb-cursor0 libxcb-xinerama0 libxcb-xinput0 \
      libsqlite3-dev libxml2-dev \
      libssl-dev zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*

# vcpkg is available for application-specific dependencies. Qt is provided by
# Ubuntu packages in this first builder generation to avoid compiling Qt itself
# on every application build.
RUN git clone https://github.com/microsoft/vcpkg.git /opt/vcpkg \
    && git -C /opt/vcpkg checkout "${VCPKG_COMMIT}" \
    && /opt/vcpkg/bootstrap-vcpkg.sh -disableMetrics

ENV VCPKG_ROOT=/opt/vcpkg \
    PATH=/opt/vcpkg:$PATH \
    CC=gcc \
    CXX=g++

RUN printf '%s\\n' \
      "Architecture: $(dpkg --print-architecture)" \
      "Compiler: $(gcc --version | head -n1)" \
      "CMake: $(cmake --version | head -n1)" \
      "Ninja: $(ninja --version)" \
      "Qt: $(qmake6 -query QT_VERSION)" \
    && test -f /usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)/cmake/Qt6/Qt6Config.cmake

WORKDIR /workspace
CMD ["bash"]
