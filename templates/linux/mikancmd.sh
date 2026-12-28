#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# Starts MikanCmd, the headless tool, from wherever this folder was unpacked. Arguments pass
# through.
source "$(dirname "${BASH_SOURCE[0]}")/mikan-env.sh"
exec "${MIKAN_ROOT}/MikanCmd" "$@"
