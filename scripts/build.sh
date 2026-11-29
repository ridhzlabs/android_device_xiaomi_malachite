#!/bin/bash
#
# SPDX-FileCopyrightText: 2026 ridhzxlabs
# SPDX-License-Identifier: Apache-2.0
#
# Release build driver for InfinityX 4.2 on malachite.
# Run from the root of a synced InfinityX 17 tree on a Linux host.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
cd "$ROOT"

export WITH_GAPPS=true
export INFINITY_BUILD_TYPE=UNOFFICIAL
export USE_CCACHE=1
unset CCACHE_DISABLE
# The host advertises 192 CPUs, but very high parallelism gets processes
# killed on shared rental hosts. Keep a moderate job count.
export USE_RBE=false

ccache -M 200G >/dev/null 2>&1 || true

# Keys first: they are outside git and must exist before product config runs.
bash device/xiaomi/malachite/scripts/setup-release-keys.sh

# Record the exact source of this build. Fails loudly on unpushed changes.
bash device/xiaomi/malachite/tools/source-snapshot.sh

. build/envsetup.sh
lunch infinity_malachite-user          # user, never userdebug

m bacon -j64

# Every APK/APEX/CAPEX must be signed by our private key set.
python3 vendor/infinity-priv/keys/check_keys.py out/target/product/malachite

echo "Build finished. Check the source ID on the device with:"
echo "  adb shell getprop ro.malachite.source.id"
