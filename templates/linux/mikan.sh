#!/usr/bin/env bash
# Starts the Mikan editor from wherever this folder was unpacked. Arguments pass through.
source "$(dirname "${BASH_SOURCE[0]}")/mikan-env.sh"
exec "${MIKAN_ROOT}/Mikan" "$@"
