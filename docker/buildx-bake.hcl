variable "DOCKER_ORG" {
  default = "kinetiqo"
}

variable "TAG" {
  default = "ubuntu24.04-qt6-v6.0"
}

target "builder" {
  context = "."
  dockerfile = "docker/Dockerfile"
  platforms = ["linux/amd64", "linux/arm64"]
  tags = [
    "${DOCKER_ORG}/trainer-builder-qt6:${TAG}",
    "${DOCKER_ORG}/trainer-builder-qt6:latest"
  ]
  cache-from = ["type=gha,scope=qt6-builder-v4"]
  cache-to = ["type=gha,mode=max,scope=qt6-builder-v4"]
}

variable "WINDOWS_BUILDER_TAG" {
  default = "ubuntu24.04-qt6.12.1-xwin-v1.0.0"
}

variable "ACCEPT_MICROSOFT_SDK_LICENSE" {
  default = "false"
}

target "windows-builder" {
  context = "."
  dockerfile = "docker/Dockerfile.windows-cross"
  target = "builder"
  platforms = ["linux/amd64"]
  args = {
    ACCEPT_MICROSOFT_SDK_LICENSE = "${ACCEPT_MICROSOFT_SDK_LICENSE}"
  }
  tags = [
    "${DOCKER_ORG}/trainer-windows-cross-builder:${WINDOWS_BUILDER_TAG}"
  ]
}
