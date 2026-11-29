# InfinityX 4.2 for malachite (branch `infinityx-4.2`)

Based on `lineage-24.0` (LineageOS 24.0 / Android 17) in this repository.
Nothing here is taken from another maintainer's ROM tree.

## Status — read this first

Done on this branch:

- InfinityX product (`infinity_malachite.mk`), lunch target and build flags.
- Maintainer identity: `INFINITY_MAINTAINER := ridhzxlabs` (drives
  `ro.infinity.maintainer`, shown as maintainer / "Who's to blame").
- `WITH_GAPPS=true`, `TARGET_HAS_UDFPS=true`.
- One private release-key set for APKs, APEXes, OTA, recovery and AVB.
- Local manifest that keeps InfinityX's own sources and adds malachite's
  hardware/vendor/device projects.
- Our own forks on branch `infinityx-4.2`, all based on InfinityX 17 (not on
  another ROM's tree):
  - `ridhzlabs/android_packages_apps_Settings`: eSIM switch bound to the
    protected TeleService bridge (no `su`).
  - `ridhzlabs/android_frameworks_native`: the libgui `BnProducerListener`
    detach ABI fix the MediaTek blobs need.
  - `ridhzlabs/android_external_libjxl`: drops the vendor variant.
- Build and key-setup scripts.

## Release build (2026-11-29)

`lunch infinity_malachite-user` + `mka bacon -j32` completed successfully on
the Linux build host (`EXIT=0`, 0 `FAILED:` actions). Source ID:
`src-00bfb8f6b4c6`.

```
Project_Infinity-X-4.2-malachite-29.11.2026-GAPPS-UNOFFICIAL.zip
SHA-256: e8c13e66b7979de552cac3a0ce8603ba0cf8298783a71994e18b9ad5d80288f3
```

Checked in the built image: `ro.build.type=user`, `ro.build.tags=release-keys`,
`ro.infinity.version=4.2`, `ro.infinity.maintainer=ridhzxlabs`,
`ro.malachite.source.id=src-00bfb8f6b4c6`. `Settings.apk` is signed with our
`platform` key, `TeleService.apk` contains `SharedSimSlotService`, the Settings
DEX contains `EsimHardwareTogglePreferenceController`, every vbmeta was made
with `vendor/infinity-priv/keys/avb_releasekey.pem`, and the OTA `otacert`
fingerprint equals `releasekey.x509.pem`. `check_keys.py` (run from the keys
directory) reports 18 third-party prebuilt APKs signed by their own vendors;
no platform APK is signed with an unknown key.

**Not verified:** no flash or device test, so no claim about boot, camera,
fingerprint, IMS or both SIM slots. Keep the private keys offline — every
later OTA must use this same set.
A device tree is not executable. "No bug, boots, all features safe" cannot be
claimed from this repository alone; see the gates at the end. The inherited
AVB and persistent-fstab findings in `bringup/SAFETY.md` are still open.

## Product and lunch

```
lunch infinity_malachite-user
m bacon
```

`user` is intentional. `userdebug`/`eng` are not release variants. Because
`PRODUCT_DEFAULT_DEV_CERTIFICATE` points at a private key set (not
`build/make/target/product/security/testkey`), the build tag becomes
`release-keys` and `ro.build.type=user`.

## Signing

`vendor/infinity-priv/keys` is created on the build host by
`scripts/setup-release-keys.sh` from ProjectInfinity-X's public template. The
template contains scripts only — the real keys are generated locally and are
never committed. Back the directory up offline; losing it means losing the
ability to sign matching OTAs.

What is signed with that one set:

| Item | Setting |
| --- | --- |
| All platform apps/APKs | `PRODUCT_DEFAULT_DEV_CERTIFICATE` |
| APEX/capex modules | `PRODUCT_CERTIFICATE_OVERRIDES` from `keys.mk` |
| Recovery OTA verification | `PRODUCT_EXTRA_RECOVERY_KEYS` |
| vbmeta, vbmeta_system, vbmeta_vendor, boot | `BOARD_AVB_*_KEY_PATH` |

`BOARD_AVB_MAKE_VBMETA_IMAGE_ARGS += --flags 3` is deliberately left as it is
in `lineage-24.0`. Changing AVB flags without validating descriptors, rollback
indices and the generated images can break boot; the current value preserves
known behaviour. The images are still signed with the release AVB key. Do not
advertise verified boot as enabled.

After a build:

```
python3 vendor/infinity-priv/keys/check_keys.py out/target/product/malachite
```

It prints any APK/APEX signed with a key outside our set. Install
`cryptography` for it (`pip3 install cryptography`).

## eSIM toggle — important constraint

The requested root command is:

```
su -c 'service call vendor.mediatek.hardware.mtkradioex.modem.IMtkRadioExModem/slot2 11 i32 192100 i32 2 s16 MIPC_SET_ESIM_STATE s16 1 i32 0'
```

It cannot be the UI implementation of this ROM:

1. `user` builds do not ship `su`. The command has nothing to run under.
2. `bringup/ESIM.md` documents that the native TeleService bridge owns HAL
   client 0 and must not coexist with another owner. A separate root
   `service call` would contend for the same client and can break eSIM.
3. Hard-coded transaction numbers and serials are not a stable API.

The supported path is already in the malachite-project Telephony and Settings
forks: a platform-settings-UID, `MODIFY_PHONE_STATE`-protected bridge in
TeleService, invoked from the Settings SIM list, with an independent modem
read-back. `manifests/infinityx.xml` brings in that Telephony fork, and the
device overlays already set `config_mtk_euicc_slot_switch=true` in both
Settings and TeleService.

The switch is implemented in our Settings fork, on InfinityX 17's own source:

- `EsimHardwareTogglePreferenceController.java` binds to
  `com.android.phone/.euicc.SharedSimSlotService` with a `Messenger`, sends
  `MSG_READ` (1) / `MSG_SELECT` (2), and reads back `arg1` = state and
  `arg2` = result. TeleService checks the caller's signature and
  `MODIFY_PHONE_STATE` before writing the modem, so no root is involved.
- `res/xml/mobile_network_settings.xml` shows the switch on Settings >
  Network & internet > SIMs > &lt;carrier&gt; (the per-SIM page). The previous
  DerpFest attempt put it in the same screen but shipped a Settings APK built
  from a different branch, which is why it was absent on the device.
- `res/values/esim_toggle_strings.xml` and `res/values/esim_slot.xml`
  (default `false`; our device overlay turns it on).

For a `userdebug` diagnostic build only, the raw service call remains useful
to inspect the HAL. It is not part of the release ROM.

## Framework port checklist

InfinityX 17 forks `frameworks/base`, `frameworks/native`, `frameworks/opt/*`,
Settings, Launcher3, Bluetooth and others. The malachite-project forks carry
Android-17 fixes for the same projects. They must be **ported as commits** onto
the InfinityX forks, not swapped in wholesale, or InfinityX features are lost.
Derive the exact commit list with:

```
git -C frameworks/base log --oneline lineage-24.0 --not LineageOS/lineage-24.0
```

and cherry-pick onto the InfinityX 17 branch of each project. Known areas from
`bringup/LINEAGE-24.md`:

- `frameworks/native`: `BnProducerListener::onBufferDetached` ABI shim and GED
  KPI timestamps (malachite blobs need the old symbol).
- `frameworks/base`: FaceSense, three-finger screenshot, backlight precision,
  screenshot flash, QS pulldown.
- `packages/apps/Settings`: native eSIM UI (see above), three-finger switch,
  refresh-rate floor.
- `packages/services/Telephony`: already replaced by the local manifest.
- `packages/modules/Bluetooth`: LE Audio fixes from lineage-23.2.
- `external/wpa_supplicant_8`: already replaced by the local manifest.

Fork each project you change into `ridhzlabs`, create a `17` branch from
InfinityX's, push, and point `manifests/infinityx.xml` at it before syncing.

## Build on the rental server

The source must be a Linux checkout; a full AOSP/InfinityX tree is far larger
than the device tree and takes hours to sync and compile.

```
mkdir -p infinityx && cd infinityx
repo init --no-repo-verify --git-lfs -u https://github.com/ProjectInfinity-X/manifest -b 17 \
  -g default,-mips,-darwin,-notdefault
mkdir -p .repo/local_manifests
cp /path/to/android_device_xiaomi_malachite/manifests/infinityx.xml .repo/local_manifests/
repo sync -c --no-clone-bundle --no-tags --optimized-fetch --prune --force-sync -j$(nproc --all)
bash device/xiaomi/malachite/scripts/build.sh
```

The rental expires quickly; budget sync + build time before starting, and keep
the generated keys backed up off-server.

## Release gates still open

These are carried from `bringup/VERIFICATION.md` and `bringup/SAFETY.md` and
are not closed by this branch:

- full `m bacon` compile and target-files/OTA audit;
- generated-image checks: sizes, DTB placement, ramdisk, dynamic partitions,
  AVB descriptors/rollback, payload exclusions;
- merged `checkvintf` for all four ODM SKUs; compiled SELinux neverallow check;
- ELF/fixup and ABI checks on the blobs;
- OTA signature verification with recovery;
- physical device tests — first boot, camera, fingerprint, radio/IMS,
  connectivity, power — under explicit authorization.

No flashing, wiping or phone operation is authorized by this repository.
