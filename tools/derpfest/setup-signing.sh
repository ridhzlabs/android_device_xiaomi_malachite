#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#
# Generate the release keys that sign every part of a DerpFest malachite
# build: APKs, APEXes, the OTA and AVB. Private keys stay in the tree under
# vendor/lineage/signing/keys, which must never be committed. Run from the
# root of the Android tree, before lunch and before mka.

set -euo pipefail

top=${ANDROID_BUILD_TOP:-$(pwd)}
keys="$top/vendor/lineage/signing/keys"

if [ ! -f "$top/build/envsetup.sh" ]; then
    echo "Run this from the root of the Android tree." >&2
    exit 1
fi

if ! command -v openssl >/dev/null; then
    echo "openssl is required to create the AVB key." >&2
    exit 1
fi

mkdir -p "$keys"
subject='/CN=DerpFest malachite release/OU=ridhzlabs'

# Every named certificate AOSP keeps in build/make/target/product/security
# resolves from DEFAULT_SYSTEM_DEV_CERTIFICATE, so generate all of them here.
for name in releasekey platform shared media networkstack sdk_sandbox \
    bluetooth nfc cts_uicc_2021 testkey verity otakey; do
    if [ ! -f "$keys/$name.pk8" ] || [ ! -f "$keys/$name.x509.pem" ]; then
        # make_key's EXIT trap exits 1 even on success, so check the files.
        (cd "$keys" && printf '\n' | "$top/development/tools/make_key" \
            "$name" "$subject") || true
    fi
    if [ ! -f "$keys/$name.pk8" ] || [ ! -f "$keys/$name.x509.pem" ]; then
        echo "Failed to generate $name" >&2
        exit 1
    fi
done

# make_key writes RSA PKCS#8 into .pk8; AVB needs a PEM private key.
if [ ! -f "$keys/avb.pem" ]; then
    openssl genrsa -out "$keys/avb.pem" 4096
fi

chmod 600 "$keys"/*.pk8 "$keys"/*.pem

echo "Release keys are in $keys"
echo "AVB public key SHA-256:"
openssl rsa -in "$keys/avb.pem" -pubout 2>/dev/null |
    openssl pkey -pubin -outform DER 2>/dev/null | sha256sum
echo
echo "Build with:"
echo "  . build/envsetup.sh"
echo "  lunch lineage_malachite cp2a user"
echo "  mka derp"
