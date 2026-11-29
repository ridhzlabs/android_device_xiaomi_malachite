#!/bin/bash
#
# SPDX-FileCopyrightText: 2026 ridhzxlabs
# SPDX-License-Identifier: Apache-2.0
#
# Generate one private release key set for the whole ROM. Run once on the
# build host, before lunch. The generated directory must NEVER be committed
# or uploaded: keep a private offline backup of it instead.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
cd "$ROOT"

KEYS_DIR=vendor/infinity-priv/keys

if [ ! -d "$KEYS_DIR" ]; then
    mkdir -p vendor/infinity-priv
    git clone https://github.com/ProjectInfinity-X/vendor_infinity-priv_keys-template "$KEYS_DIR"
fi

# Creates testkey/platform/shared/media/networkstack/releasekey + every
# APEX override named in keys.mk, and regenerates Android.bp. The template's
# script can exit nonzero after writing all keys, so check the result here.
( cd "$KEYS_DIR" && ./keys.sh ) || echo "keys.sh exited nonzero; verifying keys below"
if [ ! -f "$KEYS_DIR/releasekey.pk8" ] || [ ! -f "$KEYS_DIR/Android.bp" ]; then
    echo "Key generation failed" >&2
    exit 1
fi

# Separate AVB key: avbtool wants a private RSA PEM, not a .pk8/.x509 pair.
openssl genrsa -out "$KEYS_DIR/avb_releasekey.pem" 4096
openssl rsa -in "$KEYS_DIR/avb_releasekey.pem" -pubout \
    -out "$KEYS_DIR/avb_releasekey.pub.pem"

echo "Release keys are in $KEYS_DIR"
echo "Verify with: python3 $KEYS_DIR/check_keys.py out/target/product/malachite"
echo "DO NOT commit or publish $KEYS_DIR"
