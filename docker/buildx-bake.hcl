variable "DOCKER_ORG" {
  default = "kinetiqo"
}

variable "TAG" {
  default = "1.0"
}

target "builder" {
  context = "."
  dockerfile = "docker/Dockerfile"
  platforms = ["linux/amd64", "linux/arm64"]
  tags = [
    "${DOCKER_ORG}/trainer-builder-multiplatform:${TAG}",
    "${DOCKER_ORG}/trainer-builder-multiplatform:latest"
  ]
  cache-from = ["type=gha,scope=multiplatform-builder-v1"]
  cache-to = ["type=gha,mode=max,scope=multiplatform-builder-v1"]
}
