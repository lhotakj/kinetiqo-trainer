# syntax=docker/dockerfile:1.7
# Kinetiqo Trainer unified multiplatform builder (Docker Hub: kinetiqo/trainer-builder-multiplatform).
# Multi-architecture Ubuntu 24.04 image with Qt 6.12.1, Rust, and AppImage tooling.
# On linux/amd64 it also embeds:
#   - Android SDK/NDK, OpenJDK 21, OpenSSL, all 4 Qt 6.12.1 Android ABI kits, and Gradle seed cache
#   - Windows x64 cross-toolchain (LLVM 19 clang-cl/lld-link/llvm-rc, xwin CRT/SDK sysroot,
#     Qt 6.12.1 win64_msvc2022_64 kit, and Rust x86_64-pc-windows-msvc target)
# so Linux x64, Linux ARM64, Android Phone/TV/Play, and Windows x64 share one builder image.
ARG UBUNTU_VERSION=24.04
FROM ubuntu:${UBUNTU_VERSION}

ARG DEBIAN_FRONTEND=noninteractive
ARG TARGETARCH
ARG RUST_TOOLCHAIN=1.100.1
ARG QT_VERSION=6.12.1
ARG AQTINSTALL_REF=4c759852b1108cc801d8e24979136b895b5155d4
ARG LLVM_VERSION=19
ARG XWIN_VERSION=0.10.0
ARG XWIN_SHA256=d870eb4b2f390878af6da1ccd3cf321d22fcb72720984853b4be732ae597fc88
ARG ACCEPT_MICROSOFT_SDK_LICENSE=false
ARG ANDROID_COMPILE_SDK=36
ARG ANDROID_BUILD_TOOLS=36.0.0
ARG ANDROID_NDK_VERSION=30.0.16248370
ARG ANDROID_CMDLINETOOLS_URL=https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
ARG LINUXDEPLOY_X64_SHA256=36afdc02a991409fc418c110ecc23b1d0e89b792b437551d64a165c585efb0a1
ARG LINUXDEPLOY_ARM64_SHA256=25703f02796c400e02126d3caa844048f6bc9701e38a723e3f2644346ecec287
ARG LINUXDEPLOY_QT_X64_SHA256=cfc1055b2b9dbc08412b579f20990b7b41a17b61beaa5847dc9477c96c9e9617
ARG LINUXDEPLOY_QT_ARM64_SHA256=d5b5a9020065cefda8c7af7c9500f686b23640eac50c88201a81752c6ee2e49c
ARG LINUXDEPLOY_APPIMAGE_X64_SHA256=31e9f25d8f6169cd27cf443facf36232f95a47dd890b007adcda375cacc1b098
ARG LINUXDEPLOY_APPIMAGE_ARM64_SHA256=158b3310cc30fbebd934accc0d14a4975125882ad45a52623b7d8bccb0be7d7d

LABEL org.opencontainers.image.title="Kinetiqo Trainer Multiplatform Builder v1.0" \
      org.opencontainers.image.description="Ubuntu 24.04 Qt 6.12.1, Rust, AppImage, and (amd64) Android + Windows x64 cross-builder" \
      org.opencontainers.image.version="1.0" \
      org.kinetiqo.qt.version="${QT_VERSION}"

SHELL ["/bin/bash", "-o", "pipefail", "-c"]

COPY docker/apt-packages.txt /tmp/apt-packages.txt
COPY scripts/build-android-openssl.sh /usr/local/bin/build-android-openssl
RUN sed -i 's/\r$//' /usr/local/bin/build-android-openssl
RUN --mount=type=cache,target=/var/cache/apt,sharing=locked \
    --mount=type=cache,target=/var/lib/apt/lists,sharing=locked \
    apt-get update \
    && grep -Ev '^[[:space:]]*(#|$)' /tmp/apt-packages.txt | xargs -r apt-get install -y --no-install-recommends \
    && if [[ "${TARGETARCH}" == "amd64" ]]; then \
         apt-get install -y --no-install-recommends \
           openjdk-21-jdk-headless \
           "clang-${LLVM_VERSION}" \
           "lld-${LLVM_VERSION}" \
           "llvm-${LLVM_VERSION}" \
         && mkdir -p /opt/llvm/bin \
         && ln -sf "/usr/lib/llvm-${LLVM_VERSION}/bin/clang" /opt/llvm/bin/clang-cl \
         && for tool in clang clang++ lld-link llvm-lib llvm-rc llvm-cvtres llvm-readobj llvm-objdump llvm-mt llvm-ar llvm-ranlib; do \
              ln -sf "/usr/lib/llvm-${LLVM_VERSION}/bin/${tool}" "/opt/llvm/bin/${tool}"; \
            done; \
       fi \
    && rm -f /tmp/apt-packages.txt

# Install Qt 6.12.1 desktop kit on both architectures (also serves as QT_HOST_PATH for Android and Windows cross-builds).
RUN python3 -m venv /opt/aqt-venv \
    && /opt/aqt-venv/bin/pip install --no-cache-dir \
         "git+https://github.com/miurahr/aqtinstall.git@${AQTINSTALL_REF}" \
         pillow==13.0.0 \
         pefile==2024.8.26 \
    && case "${TARGETARCH}" in \
      amd64) qt_host=linux; qt_arch=linux_gcc_64;; \
      arm64) qt_host=linux_arm64; qt_arch=linux_gcc_arm64;; \
      *) echo "Unsupported TARGETARCH for Qt: ${TARGETARCH}" >&2; exit 1;; \
    esac \
    && /opt/aqt-venv/bin/aqt install-qt "${qt_host}" desktop "${QT_VERSION}" "${qt_arch}" -m qtconnectivity qtspeech qtmultimedia --outputdir /opt/Qt \
    && qt_install_dir="$(find "/opt/Qt/${QT_VERSION}" -mindepth 1 -maxdepth 1 -type d -print -quit)" \
    && test -n "${qt_install_dir}" \
    && ln -s "${qt_install_dir}" /opt/Qt/current \
    && ln -s /opt/Qt/current/bin/qmake /usr/local/bin/qmake6 \
    && /opt/Qt/current/bin/qmake -query QT_VERSION | grep -Fx "${QT_VERSION}"

# On linux/amd64, install Android SDK/NDK + Qt Android ABI kits + Gradle cache,
# plus Windows x64 cross-toolchain (xwin CRT/SDK sysroot + Qt win64_msvc2022_64 kit).
RUN if [[ "${TARGETARCH}" == "amd64" ]]; then \
      mkdir -p /opt/Android/Sdk/cmdline-tools /tmp/android-tools \
      && curl -fL --retry 3 "${ANDROID_CMDLINETOOLS_URL}" -o /tmp/android-tools/cmdlinetools.zip \
      && unzip -q /tmp/android-tools/cmdlinetools.zip -d /tmp/android-tools \
      && mv /tmp/android-tools/cmdline-tools /opt/Android/Sdk/cmdline-tools/latest \
      && rm -rf /tmp/android-tools \
      && yes | /opt/Android/Sdk/cmdline-tools/latest/bin/sdkmanager --sdk_root=/opt/Android/Sdk --licenses >/dev/null || true \
      && /opt/Android/Sdk/cmdline-tools/latest/bin/sdkmanager --sdk_root=/opt/Android/Sdk \
           "platform-tools" \
           "platforms;android-${ANDROID_COMPILE_SDK}" \
           "build-tools;${ANDROID_BUILD_TOOLS}" \
           "ndk;${ANDROID_NDK_VERSION}" \
      && ANDROID_NDK_ROOT="/opt/Android/Sdk/ndk/${ANDROID_NDK_VERSION}" \
         bash /usr/local/bin/build-android-openssl /opt/android-openssl \
      && for android_arch in android_arm64_v8a android_armv7 android_x86_64 android_x86; do \
           /opt/aqt-venv/bin/aqt install-qt all_os android "${QT_VERSION}" "${android_arch}" -m qtconnectivity qtspeech qtmultimedia --outputdir /opt/Qt; \
         done \
      && chmod -R a+rX /opt/Qt/${QT_VERSION} /opt/Android /opt/android-openssl \
      && find "/opt/Qt/${QT_VERSION}" -maxdepth 2 -type d -name 'bin' -path '*/android_*/bin' -exec chmod 0755 {} + \
      && find "/opt/Qt/${QT_VERSION}" -path '*/android_*/bin/*' -type f -exec chmod 0755 {} + \
      && mkdir -p /tmp/qt-android-seed /opt/gradle-cache \
      && printf '%s\n' \
           'cmake_minimum_required(VERSION 3.25)' \
           'project(SeedAndroidGradle LANGUAGES CXX)' \
           'set(CMAKE_CXX_STANDARD 20)' \
           'find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui)' \
           'qt_standard_project_setup()' \
           'qt_add_executable(seed main.cpp)' \
           'target_link_libraries(seed PRIVATE Qt6::Core Qt6::Gui)' \
           'set_target_properties(seed PROPERTIES QT_ANDROID_MIN_SDK_VERSION 28 QT_ANDROID_TARGET_SDK_VERSION 36 QT_ANDROID_COMPILE_SDK_VERSION 36 QT_ANDROID_ABIS "arm64-v8a")' \
           > /tmp/qt-android-seed/CMakeLists.txt \
      && printf '%s\n' 'int main(int, char**) { return 0; }' > /tmp/qt-android-seed/main.cpp \
      && ANDROID_SDK_ROOT=/opt/Android/Sdk \
         ANDROID_NDK_ROOT="/opt/Android/Sdk/ndk/${ANDROID_NDK_VERSION}" \
         GRADLE_USER_HOME=/opt/gradle-cache \
         "/opt/Qt/${QT_VERSION}/android_arm64_v8a/bin/qt-cmake" \
           -DANDROID_SDK_ROOT=/opt/Android/Sdk \
           -DANDROID_NDK_ROOT="/opt/Android/Sdk/ndk/${ANDROID_NDK_VERSION}" \
           -DQT_HOST_PATH=/opt/Qt/current \
           -S /tmp/qt-android-seed -B /tmp/qt-android-seed-build -G Ninja \
           -DCMAKE_BUILD_TYPE=Release \
      && ANDROID_SDK_ROOT=/opt/Android/Sdk \
         ANDROID_NDK_ROOT="/opt/Android/Sdk/ndk/${ANDROID_NDK_VERSION}" \
         GRADLE_USER_HOME=/opt/gradle-cache \
         cmake --build /tmp/qt-android-seed-build --target apk --parallel 2 \
      && test -n "$(find /tmp/qt-android-seed-build -type f -name '*.apk' -print -quit)" \
      && rm -rf /tmp/qt-android-seed /tmp/qt-android-seed-build \
      && chmod -R a+rX /opt/gradle-cache \
      && if [[ "${ACCEPT_MICROSOFT_SDK_LICENSE}" != "true" ]]; then \
           echo "ERROR: Building the amd64 multiplatform image with Windows xwin sysroot requires --build-arg ACCEPT_MICROSOFT_SDK_LICENSE=true" >&2; \
           exit 1; \
         fi \
      && mkdir -p /tmp/xwin-dl \
      && curl -fsSL --retry 3 "https://github.com/Jake-Shadle/xwin/releases/download/${XWIN_VERSION}/xwin-${XWIN_VERSION}-x86_64-unknown-linux-musl.tar.gz" -o /tmp/xwin-dl/xwin.tar.gz \
      && echo "${XWIN_SHA256}  /tmp/xwin-dl/xwin.tar.gz" | sha256sum -c - \
      && tar -xzf /tmp/xwin-dl/xwin.tar.gz -C /tmp/xwin-dl \
      && install -m 0755 "/tmp/xwin-dl/xwin-${XWIN_VERSION}-x86_64-unknown-linux-musl/xwin" /usr/local/bin/xwin \
      && rm -rf /tmp/xwin-dl \
      && xwin --accept-license --arch x86_64 --variant desktop splat --output /opt/windows-sysroot --copy \
      && rm -rf /root/.xwin-cache \
      && /opt/aqt-venv/bin/aqt install-qt windows desktop "${QT_VERSION}" win64_msvc2022_64 -m qtconnectivity qtspeech qtmultimedia --outputdir /tmp/qt-win-dl \
      && mv "/tmp/qt-win-dl/${QT_VERSION}/msvc2022_64" /opt/qt-target \
      && rm -rf /tmp/qt-win-dl \
      && chmod -R a+rX /opt/windows-sysroot /opt/qt-target; \
    fi

# Install one Rust toolchain for both native architectures (+ Windows MSVC target on amd64).
ENV RUSTUP_HOME=/opt/rustup \
    CARGO_HOME=/usr/local/cargo \
    PATH=/usr/local/cargo/bin:/opt/kinetiqo-tools/bin:$PATH
RUN curl --proto '=https' --tlsv1.2 -fsSL https://sh.rustup.rs -o /tmp/rustup-init.sh \
    && sh /tmp/rustup-init.sh -y --no-modify-path --profile minimal --default-toolchain "${RUST_TOOLCHAIN}" \
    && rm -f /tmp/rustup-init.sh \
    && if [[ "${TARGETARCH}" == "amd64" ]]; then \
         rustup target add x86_64-pc-windows-msvc; \
       fi \
    && chmod -R a+rX /opt/rustup /usr/local/cargo \
    && rustup --version \
    && rustc --version \
    && cargo --version

# Download and verify architecture-matched AppImage tools at image-build time.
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
    QT_VERSION=${QT_VERSION} \
    QT_ROOT_DIR=/opt/Qt/current \
    QT_HOST_PATH=/opt/Qt/current \
    QT_ANDROID_BASE=/opt/Qt/${QT_VERSION} \
    QT_TARGET_ROOT=/opt/qt-target \
    KINETIQO_ANDROID_OPENSSL_ROOT=/opt/android-openssl \
    CMAKE_PREFIX_PATH=/opt/Qt/current \
    ANDROID_HOME=/opt/Android/Sdk \
    ANDROID_SDK_ROOT=/opt/Android/Sdk \
    ANDROID_NDK_ROOT=/opt/Android/Sdk/ndk/${ANDROID_NDK_VERSION} \
    ANDROID_BUILD_TOOLS_VERSION=${ANDROID_BUILD_TOOLS} \
    GRADLE_SEED_HOME=/opt/gradle-cache \
    JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64 \
    PATH=/opt/Qt/current/bin:/opt/Android/Sdk/platform-tools:/opt/Android/Sdk/cmdline-tools/latest/bin:/tmp/cargo/bin:/usr/local/cargo/bin:/opt/kinetiqo-tools/bin:$PATH \
    CARGO_HOME=/tmp/cargo \
    CCACHE_DIR=/workspace/.cache/ccache \
    APPIMAGE_EXTRACT_AND_RUN=1

COPY docker/windows-builder.lock.json /opt/windows-cross/windows-builder.lock.json
COPY scripts/windows-cross-env.sh /opt/windows-cross/windows-cross-env.sh
COPY cmake/toolchains/windows-x64-clang-cl.cmake /opt/windows-cross/windows-x64-clang-cl.cmake
COPY docker/windows-toolchain-probe /opt/windows-cross/probe
COPY docker/verify-builder.sh /usr/local/bin/verify-builder

RUN sed -i 's/\r$//' /opt/windows-cross/windows-cross-env.sh /usr/local/bin/verify-builder \
    && chmod 0755 /opt/windows-cross/windows-cross-env.sh /usr/local/bin/verify-builder \
    && chmod -R a+rX /opt/windows-cross \
    && /usr/local/bin/verify-builder

WORKDIR /workspace
CMD ["bash"]
