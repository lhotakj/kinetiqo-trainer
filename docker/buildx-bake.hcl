variable "DOCKER_ORG" {
  default = "kinetiqo"
}

variable "TAG" {
  default = "ubuntu24.04-qt6-v4"
}

target "builder" {
  context = "."
  dockerfile = "docker/Dockerfile"
  platforms = ["linux/amd64", "linux/arm64"]
  tags = [
    "${DOCKER_ORG}/kinetiqo-trainer-builder:${TAG}",
    "${DOCKER_ORG}/kinetiqo-trainer-builder:latest"
  ]
  cache-from = ["type=gha,scope=qt6-builder-v4"]
  cache-to = ["type=gha,mode=max,scope=qt6-builder-v4"]
}
