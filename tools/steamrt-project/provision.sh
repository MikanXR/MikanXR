#!/bin/sh
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# The additions the build needs over the steamrt4 SDK image, run once as root inside it
# while tools/steamrt/run.sh builds the image. Every package here is a build-time need.
# What the built tree needs at run time and the Platform runtime lacks is bundled by the
# install step, not installed here. The GStreamer plugin packages are the exception in
# kind: the runtime has no GStreamer, so the install step copies the plugins it names out
# of these.

set -eu

export DEBIAN_FRONTEND=noninteractive

# The development packages InitialSetup.sh names for Ubuntu, under their Debian 13 names,
# less what the SDK image already carries. libclang is the release the SDK's own clang is.
apt-get update
apt-get install -y --no-install-recommends \
	pkg-config nasm patchelf \
	libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev \
	libgl-dev libegl-dev \
	libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
	libhpdf-dev liblua5.4-dev libavahi-client-dev \
	libpipewire-0.3-dev libgbm-dev libdrm-dev \
	libclang-19-dev \
	libgtk-3-dev libasound2-dev \
	libxss1 libxkbcommon0 \
	libjpeg-dev libpng-dev libtiff-dev zlib1g-dev \
	libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstreamer-plugins-bad1.0-dev \
	gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad
rm -rf /var/lib/apt/lists/*

# The .NET SDK the C# bindings build with. Debian packages none, so it comes from
# Microsoft's install script, at the release InitialSetup.sh's distro package tracks.
# /usr/share/dotnet is where a built program's host looks for the runtime.
dotnet_version=${dotnet_version:-10.0.115}
if [ "$(/usr/local/bin/dotnet --version 2>/dev/null || true)" != "$dotnet_version" ]; then
	curl -fsSL -o /tmp/dotnet-install.sh https://dot.net/v1/dotnet-install.sh
	bash /tmp/dotnet-install.sh --version "$dotnet_version" --install-dir /usr/share/dotnet
	ln -sf /usr/share/dotnet/dotnet /usr/local/bin/dotnet
	rm /tmp/dotnet-install.sh
fi
