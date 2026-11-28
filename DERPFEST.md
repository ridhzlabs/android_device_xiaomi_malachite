# DerpFest 17 for the Redmi Note 14 Pro 5G / POCO X7 5G (malachite)

Device tree for DerpFest 17 (Android 17), built on the LineageOS 24.0
platform. This branch is `derpfest-17`, made from malachite-project's
`lineage-24.0`. The LineageOS branch is kept untouched so upstream fixes can be
merged in the usual way.

## Building

```
repo init -u https://github.com/DerpFest-AOSP/android_manifest.git -b 17
mkdir -p .repo/local_manifests
cp device/xiaomi/malachite/manifests/derpfest.xml .repo/local_manifests/derpfest.xml
repo sync
bash device/xiaomi/malachite/tools/source-snapshot.sh
lunch lineage_malachite cp2a user
mka derp
```

DerpFest keeps the `lineage_` product prefix, so the product makefile stays
`lineage_malachite.mk` and `PRODUCT_NAME` stays `lineage_malachite`. Renaming
either makes `breakfast` unable to find the product.

Before syncing, publish every change in your own forks. A build made from
uncommitted or unpushed work is marked untraceable by the source snapshot.

## Release signing

Use the `user` variant for a release. It has no `su`, `ro.debuggable=0`,
`ro.secure=1` and `ro.adb.secure=1`, so it is the right base for a build that
must not expose root:

```
. build/envsetup.sh
lunch lineage_malachite cp2a user
mka derp
```

DerpFest signs every APK and APEX with `vendor/lineage/signing/keys/releasekey`
when that key is present and the variant is not `eng`, and wires
`otakey.x509.pem` for the OTA. This branch additionally signs vbmeta, boot and
the system/vendor hashtrees with `vendor/lineage/signing/keys/avb.pem` when it
is present. Generate the whole key set once, before building:

```
bash device/xiaomi/malachite/tools/derpfest/setup-signing.sh
```

The private keys stay in `vendor/lineage/signing/keys`, are never committed,
and must be kept for future OTA updates. Losing them means every later build
has different signatures and cannot be flashed as an incremental update over
the old one. If the keys are absent the build falls back to the AOSP test keys,
so check that both files exist before claiming a release is signed.

## What this branch changes against lineage-24.0

- `manifests/derpfest.xml`: local manifest for the DerpFest 17 tree.
- `BoardConfig.mk`: AVB signing with the generated release key when present.
- `tools/derpfest/setup-signing.sh`: generates the APK, APEX, OTA and AVB keys.
- `DERPFEST.md`: this file.
- `packages/apps/Settings` is overridden by
  `ridhzlabs/android_packages_apps_Settings`, branch `derpfest-17`. That fork
  is DerpFest 17 plus the eSIM hardware toggle described below.

Nothing in the device, vendor or kernel trees was changed for this port. No
partition layout, fstab, AVB, signing, boot, recovery, DTBO, preloader or
bootloader file was touched.

## DerpFest projects that are not overridden

DerpFest supplies its own `frameworks/base`, `packages/services/Telephony`,
`packages/modules/Bluetooth`, `packages/modules/Wifi`, `lineage-sdk` and
`vendor/lineage`. The malachite fixes that upstream carries in those projects
are therefore not present here:

- frameworks/base: PixelOS FaceSense provider. Face unlock comes from
  DerpFest's own FaceUnlock app instead.
- Telephony: native, non-root eSIM selection through the protected TeleService
  bridge. The root toggle below replaces the user-facing part of it, but it
  does not provide the bridge; normal Android eUICC profile management is
  unchanged.
- Bluetooth: LE Audio fixes. Basic Bluetooth and the MediaTek A2DP offload
  stack are unaffected.
- wpa_supplicant_8 is overridden because the WPA3 opt-out is needed by the
  MediaTek driver.
- libjxl is overridden to drop its vendor variant. Its libhwy and
  libskia_skcms dependencies are sdk-only, so the vendor variant stops soong
  before ninja is generated, and no vendor module here uses libjxl.
- frameworks/native is overridden for the libgui ABI fix the MediaTek blobs
  need. Our fork also carries the AC4 table OMX definitions that DerpFest's
  libstagefright uses.

If a full feature-parity build is wanted, cherry-pick the corresponding
malachite-project `lineage-24.0` commits onto DerpFest's forks, then point the
manifest at those forks. Each cherry-pick must be build-tested on its own.

## eSIM hardware toggle

Settings -> Network & internet -> SIMs -> <carrier> -> "Enable eSIM" is a
switch that sends the MediaTek MIPC request to the modem on slot 2:

```
enable:  service call vendor.mediatek.hardware.mtkradioex.modem.IMtkRadioExModem/slot2 \
         11 i32 192100 i32 2 s16 MIPC_SET_ESIM_STATE s16 1 i32 0
disable: service call vendor.mediatek.hardware.mtkradioex.modem.IMtkRadioExModem/slot2 \
         11 i32 193100 i32 2 s16 MIPC_SET_ESIM_STATE s16 0 i32 0
```

The switch needs root: it runs `su -c <command>`. It is always visible and
reports a missing `su` binary when tapped, refuses to switch while a call is
active, and only records the new state after the command exits successfully. It talks to the
same HAL instance and transaction that stock uses; it does not write EIDs,
profiles or firmware and does not change boot or radio configuration, so it
cannot leave the device unbootable. It can drop an active data session, which
is why the in-call guard is there.

Upstream deliberately uses a platform-signed TeleService bridge instead of
root for this. Prefer that implementation when the DerpFest Telephony fork is
available, and remove the root toggle once the bridge is in place.

## Staying in sync

```
cd device/xiaomi/malachite
git fetch upstream lineage-24.0
git merge upstream/lineage-24.0
git push origin HEAD:derpfest-17
```

Do the same for every forked repository. Resolve conflicts in the merge
commit; never squash or rebase upstream fixes.

## Verification status

Source was prepared from the upstream `lineage-24.0` tree of 2026-11-28 and
DerpFest's `17` manifest of the same date. It has not been built or flashed
here: this environment has no Android build tree or device attached. Before
publishing a build, sync the tree, run `mka bacon`, install over an existing
DerpFest 17 build with the same vendor and kernel, and check Wi-Fi, Bluetooth,
camera, fingerprint, IMS and both SIM slots. The source ID recorded by
`tools/source-snapshot.sh` should be included with the release notes.
