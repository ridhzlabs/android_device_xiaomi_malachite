# Lunaris AOSP 3.13 for malachite

Branch `lunaris-16.2`, based on `nanerb25/android_device_xiaomi_malachite`
`lineage-23.2` (Android 16.2), with selected device fixes backported from the
`lineage-24.0` tree.

## Backported fixes

Applied as clean cherry-picks from `lineage-24.0` (each keeps its author):

- stock touch timer, buffer counts and SD video colour (`vendor.prop`)
- two stock SurfaceFlinger settings (`vendor.prop`)
- stock-sized zram (`device.mk`, `vendor.prop`, `configs/fstab.zram`)
- thermal: drop the 43 C charging step, add stock off-mode charging table
- stock speaker volume curves
- standard brightness slider curve
- touch HAL: read the display event length as the driver writes it
- UDFPS: ignore display touches only for keyguard authentication
- install `libpowerhalwrap_vendor`
- optional battery-saver CPU cap

Skipped: `malachite: camera: preserve MiCamera vendor stream sizes` — it
conflicts in `sepolicy/vendor/platform_app.te` because Android 16 uses a
different app domain. Do not force it without reviewing both policies.

`device/mediatek/sepolicy_vndr` is deliberately taken from LineageOS 23.2,
not from FMIUI: the FMIUI `lineage-23.2` branch has been merged from 24.0 and
uses Android 17 types (`platform_app_36`, `platform_app_all`) and neverallows
that fail on Android 16.

## Product

```
lunch lineage_malachite-bp4a-user
m bacon
```

`WITH_GMS := true` and `TARGET_CUSTOM_UDFPS := true`. `LUNARIS_BUILD_TYPE`
stays `Community`, so the private keys are picked up from
`vendor/lineage-priv/keys/keys.mk`. Maintainer is
`ro.lunaris.maintainer=ridhzxlabs`.

## Signing

`scripts/setup-release-keys.sh` generates one key set in
`vendor/lineage-priv/keys` (APK/APEX/OTA/recovery plus `avb_releasekey.pem`),
based on the public LineageOS key-template scripts. `BoardConfig.mk` points
all vbmeta images at that AVB key; `--flags 3` is kept from the base tree.

Keys are never committed. Back the directory up offline: every later OTA
must be signed with the same set.

## Building

```
repo init -u https://github.com/Lunaris-AOSP/android -b 16.2 --git-lfs
mkdir -p .repo/local_manifests
cp device/xiaomi/malachite/manifests/lunaris.xml .repo/local_manifests/
repo sync -c --force-sync --no-clone-bundle --no-tags
# inside tmux/byobu, with a login shell:
bash device/xiaomi/malachite/scripts/build.sh
```

Keep the server's build environment (`CUSTOM_NINJA_BIN`, RBE, ccache)
unchanged. Do not start builds outside a persistent session.

## Release build (2026-11-29)

`lunch lineage_malachite-bp4a-user` + `mka bacon -j32` completed successfully
(`EXIT=0`, 0 `FAILED:` actions). A fresh sync (not a copied Android 17 tree)
was needed: mixed module-SDK state caused Soong failures.

```
Lunaris-AOSP-malachite-Community-3.13-GMS-2026112909.zip   3.1 GB
SHA-256: 0ec418b598a22e49733f2fde902f6f5dfc26881e482751408e890c8a46ace506
```

Verified in the image: `ro.build.type=user`, `ro.build.tags=release-keys`,
`ro.lunaris.maintainer=ridhzxlabs`, `ro.lunaris.package.type=GMS-Community`,
`persist.sys.with_google_apps=true`. The OTA `otacert` fingerprint matches
`vendor/lineage-priv/keys/releasekey.x509.pem`, and all 11 vbmeta images were
made with `avb_releasekey.pem`.

## Not verified by this repository

No device test is authorized here. Before release, check boot, camera,
fingerprint, radio/IMS, Wi-Fi, Bluetooth and both SIM slots on the phone, and
record the exact repo revisions used for the build.
