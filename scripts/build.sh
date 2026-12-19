#!/bin/bash
#
# SPDX-FileCopyrightText: 2026 ridhzxlabs
# SPDX-License-Identifier: Apache-2.0
#
# Release build driver for crDroid 13 on malachite.
# Run inside a persistent tmux/byobu session with a login shell on Linux.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
cd "$ROOT"

# Server build env (CUSTOM_NINJA_BIN, RBE, ccache) must stay as provided.
export WITH_GMS=false

bash device/xiaomi/malachite/scripts/setup-release-keys.sh

. build/envsetup.sh
lunch lineage_malachite-cp2a-user     # user, never userdebug

mka bacon -j$(nproc)

echo "Build finished. Remember to publish the repo revision list with the release."
