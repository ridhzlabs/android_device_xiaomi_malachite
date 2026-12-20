# malachite: how to build every ROM

Device tree: https://github.com/FMIUI/android_device_xiaomi_malachite
Every ROM has its own branch, and every branch has its own local manifest. All projects come from FMIUI.

| ROM | Android | Device branch | Local manifest (in that branch) | Product |
|---|---|---|---|---|
| Shinkai | 17 | `shinkai` | `malachite.xml` | `shinkai_malachite` |
| Penguin OS | 17 | `clo` | `penguin.xml` | `aospa_malachite` |
| PixelOS | 17 | `pixelos` | `manifests/pixelos.xml` | `custom_malachite` |
| Project Infinity X | 17 | `infinityx-17` | `manifests/infinityx.xml` | `infinity_malachite` |
| Lunaris | 16 | `lunaris` | `lunaris_local_manifest.xml` | `lineage_malachite` |
| LineageOS | 17 | `lineage-24.0` | `manifests/lineage.xml` | `lineage_malachite` |

`lineage-24.0` is the shared Android 17 base and also builds LineageOS 24.0 itself (`lineage_malachite`). Build Shinkai from `shinkai`.

Vendor tree, by whether the ROM builds `android.frameworks.displayservice@1.0` from source:
- **`shinkai`** (no stock IDisplayService library): Shinkai (its patches restore it) and Penguin OS (CLO keeps it).
- **`lineage-24.0`** (with stock's copy, renamed to `lineage.*`): PixelOS (AOSP 17) and Infinity X (LineageOS 24), whose frameworks no longer have it.
- **`lineage-23.2`**: Lunaris (Android 16).

If a build fails with `partition is different ... android.frameworks.displayservice@1.0`, the ROM has the source: use vendor `shinkai`. If it fails with `depends on undefined module "android.frameworks.displayservice@1.0"`, it doesn't: use `lineage-24.0`.

---

## 0. Once per server

```
sudo apt install git git-lfs repo ccache tmux curl python3
git lfs install
git config --global user.name "Zoro"; git config --global user.email "<your email>"
```

Rules that keep builds clean:
- **Only one ROM source tree on the server at a time** (server rule). To build another ROM: finish and upload the current one, delete its folder (`rm -rf ~/penguin`), then sync the next.
- One folder per ROM (`~/shinkai`, `~/penguin`, ...). Never mix two ROMs in one folder.
- Run long jobs in tmux: `tmux new -s build`, detach with Ctrl-b then d, come back with `tmux attach -t build`.
- Start every build in a fresh shell. Don't pipe `lunch` or `breakfast` through `tee`.
- Keys: same keys every time for each ROM, or dirty flashing breaks. Never put keys in git.

Short form of each step:
- **Sync:** `repo init` → copy the local manifest → `repo sync`
- **Keys:** put them in place
- **Build:** `source build/envsetup.sh` → `lunch` → `m`

---

## 1. Shinkai (Android 17), the main ROM

```
mkdir ~/shinkai && cd ~/shinkai
repo init --depth=1 -u https://github.com/ShinkaiProject/shinkai_manifest.git -b heptakaideka --git-lfs
mkdir -p .repo/local_manifests
curl -fsSL https://raw.githubusercontent.com/FMIUI/android_device_xiaomi_malachite/shinkai/malachite.xml -o .repo/local_manifests/malachite.xml
repo sync -c --force-sync --no-tags --no-clone-bundle -j16
```
Do **not** build from `feature/aod-fod-120`: it breaks screen-off fingerprint with AOD off (tested 2026-12-19). `malachite.xml` already points at `shinkai`.

Keys (`shinkai.tar.gz` has a `keys/` folder with `keys.mk`):
```
mkdir -p vendor/lineage-priv && tar xzf ~/shinkai.tar.gz -C vendor/lineage-priv
ls vendor/lineage-priv/keys/keys.mk      # must exist
```

Build (in tmux):
```
source build/envsetup.sh
bash device/xiaomi/malachite/patches/apply-core.sh
bash device/xiaomi/malachite/patches/apply-frameworks.sh
lunch shinkai_malachite-cp2a-user
m shinkai 2>&1 | tee build.log
```
- **Output:** `out/target/product/malachite/Shinkai-Project_malachite-heptakaideka-<date>.zip`
- **Check it's signed:** `grep -c "release-keys" out/target/product/malachite/system/build.prop`. This must be at least 1.
- **If a patch fails:** look for "malachite-patch-failed" in the output. The patches must be refreshed before building.

---

## 2. Penguin OS (Android 17, CLO/AOSPA base)

```
mkdir ~/penguin && cd ~/penguin
repo init -u https://github.com/Project-PenguinOS/manifest -b celerity --git-lfs
mkdir -p .repo/local_manifests
curl -fsSL https://raw.githubusercontent.com/FMIUI/android_device_xiaomi_malachite/clo/penguin.xml -o .repo/local_manifests/malachite.xml
repo sync -c --force-sync --no-tags --no-clone-bundle -j16
```

Keys (`penguin-keys-*.tar.gz` has a `keys/` folder, APEX keys included):
```
mkdir -p vendor/aospa-priv && tar xzf ~/penguin-keys-20261115.tar.gz -C vendor/aospa-priv
ls vendor/aospa-priv/keys/releasekey.pk8   # must exist
```

Build (in tmux). The keys already include the APEX keys, so one signed build is enough:
```
./rom-build.sh malachite -t user -g -s vendor/aospa-priv/keys -j$(nproc --all) 2>&1 | tee build.log
```
- **Output:** `PenguinOS-...-malachite.zip` in the source root, next to `...-signed-target_files.zip`.
- **Harmless message:** `No beans found for the device (malachite)`.
- **First flash:** take `boot.img` and `vendor_boot.img` from the signed target-files zip and run `fastboot flash boot` and `fastboot flash vendor_boot`. Then hold Volume Up while rebooting to reach recovery, `adb sideload` the zip, and format data.

---

## 3. PixelOS (Android 17)

```
mkdir ~/pixelos && cd ~/pixelos
repo init -u https://github.com/PixelOS-AOSP/android_manifest.git -b seventeen-qpr2 --git-lfs
mkdir -p .repo/local_manifests
curl -fsSL https://raw.githubusercontent.com/FMIUI/android_device_xiaomi_malachite/pixelos/manifests/pixelos.xml -o .repo/local_manifests/malachite.xml
repo sync -c --force-sync --no-tags --no-clone-bundle -j16
```
(If your earlier PixelOS builds used the `seventeen` branch, use `-b seventeen` instead.)

Keys: PixelOS reads them from the path its vendor config names. Find it with:
```
grep -rn "priv/keys" vendor/custom/config | head
```
Put your PixelOS keys there.

Build:
```
source build/envsetup.sh
breakfast malachite user
m pixelos 2>&1 | tee build.log
```
- **Output:** `out/target/product/malachite/PixelOS_malachite-*.zip`

---

## 4. Project Infinity X (Android 17)

```
mkdir ~/infinity && cd ~/infinity
repo init --no-repo-verify --git-lfs -u https://github.com/ProjectInfinity-X/manifest -b 17 -g default,-mips,-darwin,-notdefault
mkdir -p .repo/local_manifests
curl -fsSL https://raw.githubusercontent.com/FMIUI/android_device_xiaomi_malachite/infinityx-17/manifests/infinityx.xml -o .repo/local_manifests/malachite.xml
repo sync -c --no-clone-bundle --no-tags --optimized-fetch --prune --force-sync -j16
```

Keys come from your private repo, so you need `gh auth login` first:
```
git clone -b QPR3 https://github.com/FMIUI/infinity_priv_keys_malachite vendor/infinity-priv/keys
```
If that folder only has `releasekey`, run `cd vendor/infinity-priv/keys && ./keys.sh` once. Then commit the generated keys to that private repo, so every build uses the same keys.

Keys used for the 2026-12-19 build: Zoro's archive (`infinityandderp.gpg`, ask him for the password) extracted into `vendor/infinity-priv/keys`, plus `~/infinity-extra-keys.tar.gz` (a generated `nfc` key, which the archive lacks), `testkey` = a copy of `releasekey`, and `keys.mk` with one line: `PRODUCT_DEFAULT_DEV_CERTIFICATE := vendor/infinity-priv/keys/releasekey`.

Build (this tree's lunch takes product, release and variant as separate words):
```
. build/envsetup.sh
lunch infinity_malachite cp2a user
m bacon 2>&1 | tee build.log
```
- **Output:** `out/target/product/malachite/Project_Infinity-X-*.zip`
- **Gapps:** built in by default (`WITH_GAPPS ?= true`). Use `WITH_GAPPS=false m bacon` for vanilla.

---

## 5. Lunaris (Android 16)

```
mkdir ~/lunaris && cd ~/lunaris
repo init -u https://github.com/Lunaris-AOSP/android -b 16.2 --git-lfs
mkdir -p .repo/local_manifests
curl -fsSL https://raw.githubusercontent.com/FMIUI/android_device_xiaomi_malachite/lunaris/lunaris_local_manifest.xml -o .repo/local_manifests/malachite.xml
repo sync -c -j16 --force-sync --no-clone-bundle --no-tags
```
If the vendor blobs come down as tiny text files (LFS pointers), run `cd vendor/xiaomi/malachite && git lfs pull && cd -`.

Keys in `vendor/lineage-priv/keys`, the same way as Shinkai, but with `~/lunaris-keys.tar.gz`:
```
mkdir -p vendor/lineage-priv && tar xzf ~/lunaris-keys.tar.gz -C vendor/lineage-priv
```
Patches are applied automatically by BoardConfig.mk (no manual apply step).

Build:
```
source build/envsetup.sh
lunch lineage_malachite-bp4a-user
m bacon 2>&1 | tee build.log
```
- **Output:** `out/target/product/malachite/Lunaris-*.zip`
- **Ignore `manifests/malachite.xml` on this branch.** It's an old file; use `lunaris_local_manifest.xml`.


---

## 6. LineageOS 24.0 (Android 17)

```
mkdir ~/lineage && cd ~/lineage
repo init -u https://github.com/LineageOS/android.git -b lineage-24.0 --git-lfs
mkdir -p .repo/local_manifests
curl -fsSL https://raw.githubusercontent.com/FMIUI/android_device_xiaomi_malachite/lineage-24.0/manifests/lineage.xml -o .repo/local_manifests/malachite.xml
repo sync -c --force-sync --no-tags --no-clone-bundle -j16
```
Keys (generated 2026-12-19, Zoro keeps `lineage-keys.tar.gz`; always the same ones):
```
mkdir -p vendor/lineage-priv && tar xzf ~/lineage-keys.tar.gz -C vendor/lineage-priv
```
Build (patches apply automatically from BoardConfig.mk):
```
source build/envsetup.sh
lunch lineage_malachite-cp2a-user
m bacon 2>&1 | tee build.log
```
- **Output:** `out/target/product/malachite/lineage-24.0-*-UNOFFICIAL-malachite.zip`
- **No Google apps** (plain LineageOS). Vendor branch is `shinkai` because apply-core.sh restores IDisplayService from source.
---

## What changed on 2026-12-19, and where it could break

| Change | Affects | Tested? |
|---|---|---|
| hardware_mediatek merged with LineageOS updates; the `libladder` stub sits in the `libaedv` namespace | all A17 ROMs | Shinkai check build ✅ |
| sepolicy_vndr merged; NFC labels now come from it and the device tree no longer has them | all A17 ROMs | Shinkai check build ✅ |
| vendor: stock libladder dropped; bluetooth.audio and netdagent renamed `_stock`; face unlock added | all A17 ROMs | Shinkai check build ✅ |
| vendor `lineage-24.0`: stock IDisplayService client added (PixelOS, Infinity X); Penguin moved to vendor `shinkai` after its first build failed on it | Penguin, PixelOS, Infinity X | Penguin rebuild running |
| manifests switched from malachite-project to FMIUI | all | Penguin build running now |
| `infinityx.xml` now also syncs the device tree; new `pixelos.xml` | Infinity X, PixelOS | not built yet |
| Lunaris vendor: sRGB saturation and Dolby config only | Lunaris | not built yet |
| 30 Hz AOD through the display DOZE state (SystemUI overlay) + automatic AOD brightness (udfps) | all ROMs | Penguin 20261219-1052, testing |
| Penguin only: double tap to wake through vendor.aospa.power (`power/aospa`) | Penguin | Penguin 20261219-1052, testing |
| Boost charging switch (Settings patch 0002 + init + sepolicy) | Penguin first, then all | Penguin 20261219-1052, testing |

Later on 2026-12-19 (afternoon):

| Change | Affects | Tested? |
|---|---|---|
| Penguin double tap to wake: overlay `config_enableKeyHandler` true + KeyHandler proximity patch | Penguin | Penguin 20261219-1333 ✅ DT2W works (Zoro) |
| Smoothness: hwui + libgui MediaTek FPSGO/GED, SurfaceFlinger fixes, rebased per ROM | all Lineage-based branches | Shinkai 1416 + Lunaris 3.14 built ✅; lineage-24.0/pixelos/infinityx-17 apply-checked only |
| Boost charging Settings switch (patch `packages/apps/Settings/0002`) | all branches | Shinkai + Lunaris built ✅ |
| `apply-frameworks.sh` now also patches frameworks/native (it skipped it on 4 branches) | lineage-24.0, pixelos, infinityx-17, lunaris | Lunaris built ✅ |
| Lunaris: removed Shinkai-only IMS/updater modules; no SMPTE 2094-50 patch (Android 16 lacks it) | Lunaris | built ✅ |
| extras `sepolicy-patch.sh`: `platform_app` on Android 16 | Lunaris | built ✅ |

All branches have 30 Hz AOD, AOD brightness, boost charging (switch + device side) and the smoothness patches.

**Known upstream break (Shinkai, 2026-12-19):** `vendor/custom` commit 692e1ca adds `PixelNowPlaying`, which exists in no repo, so the build stops with `includes non-existent modules ... PixelNowPlaying`. Until Shinkai fixes it, comment out those 3 lines in `vendor/custom/config/common.mk` in your tree (do not push anything for it).

**If a build fails:**
1. Find the first error: `grep -m5 -E "^FAILED:|error:|malachite-patch-failed" build.log`.
2. Send that file.

## When the ROM changes upstream and breaks the build

ROMs change every day; our device branch stays the same until we change it. What usually breaks, and what to do:

| Error | Cause | Fix |
|---|---|---|
| `malachite-patch-failed: <file> does not apply` | the ROM changed a file one of our patches edits | refresh that one patch on the new source (an agent can do it in minutes); the rest of the build is fine |
| `includes non-existent modules in PRODUCT_PACKAGES` | the ROM or our device.mk names something not in the tree | if it is the ROM's line (like PixelNowPlaying): comment it out locally; if ours: fix the branch |
| `unknown type X` / sepolicy errors | the ROM renamed or removed a sepolicy type | small fix in our sepolicy (or extras) |
| C++ `error:` in frameworks/native or base | a patch applied but no longer fits the code | refresh that patch |

Rules that keep this safe:
- Our patches stop applying (they do not half-apply), and the message names the exact file.
- Upstream breaks of the ROM itself: fix locally in the tree, never push ROM repos.
- Keep the last good zip in `~/releases` until the new one boots.
- After any fix: build, test, then push the branch (normal push).

The most likely errors after today's changes:
- `partition is different ... prebuilt_<name>`: the vendor has a stock library that the ROM also builds from source.
- `module X ... depends on undefined module Y`: a library is missing from the vendor branch this ROM uses.
- `Multiple different specifications`: duplicate sepolicy labels.
