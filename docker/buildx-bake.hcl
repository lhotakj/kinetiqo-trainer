variable "IMAGE" {
  default = "ghcr.io/lhotakj/kinetiqo-qt6-builder"
}

variable "TAG" {
  default = "ubuntu24.04-qt6"
}

target "builder" {
  context = "."
  dockerfile = "docker/Dockerfile"
  platforms = ["linux/amd64", "linux/arm64"]
  tags = ["${IMAGE}:${TAG}"]
  cache-from = ["type=gha,scope=qt6-builder"]
  cache-to = ["type=gha,mode=max,scope=qt6-builder"]
}
