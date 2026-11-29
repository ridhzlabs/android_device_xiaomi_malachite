#!/bin/bash
#
# SPDX-FileCopyrightText: 2026 ridhzxlabs
# SPDX-License-Identifier: Apache-2.0
#
# Release build driver for Lunaris AOSP 3.13 on malachite.
# Run inside a persistent tmux/byobu session with a login shell on Linux.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
cd "$ROOT"

# Server build env (CUSTOM_NINJA_BIN, RBE, ccache) must stay as provided.
export WITH_GMS=true
export LUNARIS_BUILD_TYPE=Community

bash device/xiaomi/malachite/scripts/setup-release-keys.sh

. build/envsetup.sh
lunch lineage_malachite-bp4a-user          # user, never userdebug

m bacon

echo "Build finished. Remember to publish the repo revision list with the release."
