# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# What tools/steamrt/run.sh needs to know about this checkout. Sourced by it, as bash.

# The local image, which holds the SDK image plus what provision.sh beside this file adds
STEAMRT_IMAGE_NAME="mikan-steamrt4"

# The folders the container gets its own copies of, kept under build-steamrt/ on the host
STEAMRT_TREES=(build deps dist)
