# Using the image

```bash
docker pull ghcr.io/lhotakj/kinetiqo-qt6-builder:ubuntu24.04-qt6

docker run --rm -it \
  -v "$PWD:/workspace" \
  -w /workspace \
  ghcr.io/lhotakj/kinetiqo-qt6-builder:ubuntu24.04-qt6 \
  bash
```

Inside the container:

```bash
./scripts/verify-image.sh
cmake -S . -B build -G Ninja \
  -DKINETIQO_BUILD_GUI=ON \
  -DKINETIQO_REQUIRE_GUI=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The application repository must provide its own CMake project and tests.
