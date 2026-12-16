#!/usr/bin/env bash
# Local aarch64 SDK fallback for macOS hosts without sfdk.
set -euo pipefail
project=$1
output="$PWD/dist/sailfish"
deps=${SAILFISH_SDK_RPMS:-"$PWD/dist/sdk"}
volume=${SAILFISH_VOLUME:-sailfish-5.1.0.11-aarch64-probe}
image=${SAILFISH_IMAGE:-localhost/sailfish-arm64-probe:local}
podman volume exists "$volume" || { echo "Missing Sailfish SDK volume: $volume" >&2; exit 1; }
mkdir -p "$output/RPMS" "$deps"
manifest="$PWD/linux/sailfish/sdk.sha256"
while read -r digest rpm; do
  if [[ ! -f "$deps/$rpm" ]]; then
    curl -fsSL --retry 2 "https://releases.jolla.com/releases/5.1.0.11/jolla/aarch64/oss/aarch64/$rpm" -o "$deps/$rpm.part"
    mv "$deps/$rpm.part" "$deps/$rpm"
  fi
done < "$manifest"
podman run --rm --network none --pull=never \
  -v "$manifest:/sdk.sha256:ro" -v "$volume:/sdk:ro" -v "$deps:/deps:ro" -v "$project:/input:ro" \
  -v "$output/RPMS:/output" --entrypoint /bin/bash "$image" -ec '
    mkdir /target
    cp -a /sdk/. /target/
    touch /target/dev/null
    cp -R /input /target/tmp/live
    cd /deps
    sha256sum -c /sdk.sha256
    while read -r digest rpm; do cp "$rpm" /target/tmp/; done < /sdk.sha256
    chroot /target bash -ec "rpm -U --nodeps --noscripts --replacepkgs /tmp/*.rpm"
    cd /target/tmp/live
    # Keep the large generated translation units within a 2 GB VM.
    echo "target_compile_options(harbour-gea-live PRIVATE -O1 -g0)" >> CMakeLists.txt
    echo "set_source_files_properties(generated/index.cpp generated/gea_runtime_builtins.cpp PROPERTIES COMPILE_OPTIONS \"-O0;-g0;--param=ggc-min-expand=5;--param=ggc-min-heapsize=4096\")" >> CMakeLists.txt
    chroot /target rpmbuild -bb --define "_builddir /tmp/live" \
      --define "_rpmdir /tmp/packages" --define "_smp_mflags -j1" \
      /tmp/live/rpm/harbour-gea-live.spec
    cp /target/tmp/packages/aarch64/harbour-gea-live-[0-9]*.rpm /output/
  '
