#!/bin/bash
#
# SPDX-FileCopyrightText: 2026 ridhzxlabs
# SPDX-License-Identifier: Apache-2.0
#
# Generate one private release key set for crDroid. Run once on the build
# host before lunch. Never commit the generated directory. Re-running this
# script keeps the existing keys so OTA signatures stay stable.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
cd "$ROOT"

KEYS_DIR=vendor/lineage-priv/keys

if [ -f "$KEYS_DIR/releasekey.pk8" ] && [ -f "$KEYS_DIR/Android.bp" ] && [ -f "$KEYS_DIR/avb_releasekey.pem" ]; then
    echo "Release keys already exist in $KEYS_DIR, keeping them"
    exit 0
fi

if [ ! -d "$KEYS_DIR" ]; then
    mkdir -p vendor/lineage-priv
    git clone https://github.com/ProjectInfinity-X/vendor_infinity-priv_keys-template "$KEYS_DIR"
fi

# The template is the LineageOS key generator; repoint it at lineage-priv.
sed -i 's#vendor/infinity-priv/keys#vendor/lineage-priv/keys#g' "$KEYS_DIR/keys.mk"

# The template script can exit nonzero after writing all keys.
( cd "$KEYS_DIR" && ./keys.sh ) || echo "keys.sh exited nonzero; verifying keys below"
if [ ! -f "$KEYS_DIR/releasekey.pk8" ] || [ ! -f "$KEYS_DIR/Android.bp" ]; then
    echo "Key generation failed" >&2
    exit 1
fi

# AVB needs a private RSA PEM, not a .pk8/.x509 pair.
openssl genrsa -out "$KEYS_DIR/avb_releasekey.pem" 4096
openssl rsa -in "$KEYS_DIR/avb_releasekey.pem" -pubout \
    -out "$KEYS_DIR/avb_releasekey.pub.pem"

echo "Release keys are in $KEYS_DIR"
echo "Verify with: cd $KEYS_DIR && python3 check_keys.py ../../../out/target/product/malachite"
echo "DO NOT commit or publish $KEYS_DIR"
echo "Platform cert SHA-256: $(openssl x509 -in $KEYS_DIR/platform.x509.pem -noout -fingerprint -sha256)"
