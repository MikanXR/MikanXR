# The Linux release build host: Valve's steamrt4 SDK image, the build environment of Steam
# Linux Runtime 4.0, plus what provision.sh adds over it. A release binary links against
# this image's C library and C++ runtime, which are the floor a Steam title runs on.
# tools/steamrt/run.sh builds this file for a workstation and the release workflow builds
# the same file, so the two cannot drift. The steamrt_build argument is the one place the
# SDK's build is pinned.
ARG steamrt_build=4.0.20260805.254769
FROM registry.gitlab.steamos.cloud/steamrt/steamrt4/sdk:${steamrt_build}

COPY provision.sh /tmp/mikan-provision.sh
RUN sh /tmp/mikan-provision.sh && rm /tmp/mikan-provision.sh
