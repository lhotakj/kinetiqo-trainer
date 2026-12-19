variable "DOCKER_ORG" {
  default = "kinetiqo"
}

variable "TAG" {
  default = "ubuntu24.04-qt6-v1.0"
}

variable "ACCEPT_MICROSOFT_SDK_LICENSE" {
  default = "false"
}

target "builder" {
  context = "."
  dockerfile = "docker/Dockerfile"
  platforms = ["linux/amd64", "linux/arm64"]
  args = {
    ACCEPT_MICROSOFT_SDK_LICENSE = "${ACCEPT_MICROSOFT_SDK_LICENSE}"
  }
  tags = [
    "${DOCKER_ORG}/trainer-builder-multiplatform:${TAG}",
    "${DOCKER_ORG}/trainer-builder-multiplatform:latest"
  ]
  cache-from = ["type=gha,scope=multiplatform-builder-v1"]
  cache-to = ["type=gha,mode=max,scope=multiplatform-builder-v1"]
}
