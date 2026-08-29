FROM docker.io/highcanfly/llvm4msvc@sha256:be36de9c334ab15e574ded44935c1e8330d6e16f7bf040abf04eedeeb04b30cd

RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ninja-build \
    && rm -rf /var/lib/apt/lists/*

RUN xwin --accept-license \
        --arch x86 \
        --sdk-version 10.0.26100 \
        --crt-version 14.43.17.13 \
        --temp splat \
        --output /opt/msvc \
    && ln -s synchronization.lib /opt/msvc/sdk/lib/um/x86/Synchronization.lib

ENV CMAKE_BUILD_PARALLEL_LEVEL=4

WORKDIR /work
ENTRYPOINT ["/work/scripts/build.sh"]
