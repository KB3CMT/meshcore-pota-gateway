# Combined PR test firmware

Branch: `test/combined-pr-fixes` on `KB3CMT/meshcore-pota-gateway`.

Base upstream dev: `5e2ea79a62746e214e65aa8f8bd3d7ad02b777fa` (meshcore-dev/MeshCore `dev`).

Firmware version string: `v1.19.0prtest` (no hyphen; the splash strips everything after the first `-`). `ver` also appends the short git hash at build time, for example `v1.19.0prtest-0829d987`.

This package is upstream dev plus the KB3CMT review branches listed below. It does **not** include POTA gateway code.

Serial CLI is 115200 8N1 on USB. Commands below are the ones that exist on this tree. Default admin password on these images is `password`. Room guest password is `hello`.

## PR table

Heads are the live PR tips that were merged (or skipped) onto dev.

| PR | Head | Status | Notes |
| --- | --- | --- | --- |
| [#3473](https://github.com/meshcore-dev/MeshCore/pull/3473) packet-parse-bounds | `27f165d2` | included | dev already had some Dispatcher/Utils/BaseChatMesh work; remaining Mesh/Packet/companion pieces and native tests landed |
| [#3475](https://github.com/meshcore-dev/MeshCore/pull/3475) room-login-acl | `e7bb3d44` | included | |
| [#3476](https://github.com/meshcore-dev/MeshCore/pull/3476) uitask-boot-splash | `2ae0b698` | skipped | dev moved room/sensor UITask to `src/helpers/ui/server/UITask.cpp` and already sets `_started_at` in `begin()`. Merge aborted; no extra patch |
| [#3477](https://github.com/meshcore-dev/MeshCore/pull/3477) identity-advert-cli | `806bb220` | skipped | replaced by the three split branches; do not apply both |
| [#3484](https://github.com/meshcore-dev/MeshCore/pull/3484) contact-save-atomic | `24c76008` | included | STM32 blank-flash format is native-only on these boards |
| [#3485](https://github.com/meshcore-dev/MeshCore/pull/3485) valid-node-name | `d9caf36f` | included | kept original `[ ] \ : , ? *` filter plus UTF-8/length/control checks |
| [#3486](https://github.com/meshcore-dev/MeshCore/pull/3486) region-export-bounds | `16878be3` | included | |
| [#3487](https://github.com/meshcore-dev/MeshCore/pull/3487) long-press-confirm | `149d07ab` | included | UITask moved; confirm-arming applied to companion-new (these boards), companion-tiny, and meshpocket |
| [#3488](https://github.com/meshcore-dev/MeshCore/pull/3488) sensor-list-bounds | `49e83c95` | partial | dev already pages `sensor list` in the 160-byte buffer. Combined dev paging (NULL-safe names, `next_reserve` 16) with this PR's start-index check (`Err - bad start`) |
| [#3489](https://github.com/meshcore-dev/MeshCore/pull/3489) esp32s3-wifi-ble | `367d8731` | included | Heltec V3 BLE companion already has `ENABLE_WIFI_INTERFACE` + `BLE_PIN_CODE` |
| [#4252](https://github.com/meshcore-dev/MeshCore/pull/4252) identity-store-save-result | `1e9899f5` | included | closed split of #3477; included anyway |
| [#4253](https://github.com/meshcore-dev/MeshCore/pull/4253) advert-parser-bounds | `05c3d8ae` | included | |
| [#4254](https://github.com/meshcore-dev/MeshCore/pull/4254) cli-exact-toggle-tokens | `d39d5167` | included | |

CMD_SET_ADVERT_NAME validation was not added.

## Conflicts

- **#3485** `test/mocks/Arduino.h`: dev uses `cstdio`/`cstring`; the PR used `stdio.h`. Kept dev.
- **#3488** `src/helpers/CommonCLI.cpp`: dev already paged the sensor list. Kept dev paging and added the PR's start-index validation. Unused `tail_reserve` from the PR was not kept.
- **#3487**: git mapped the old UITask onto companion-tiny and meshpocket, not companion-new. Combined dev recents/power-bank state with `_armed` confirm logic, then applied the same to `src/helpers/ui/companion-new/UITask.cpp` (Heltec V3, RAK4631, T096 companion).
- **#3476**: modify/delete on examples UITask files that dev deleted. Aborted.

## Native tests

```
pio test -e native
```

118 cases passed. `test_companion_node_prefs` is skipped (`#if 0` in dev). `test_kiss_modem` is ignored by the native env.

Native-only coverage (hard to inject on these boards):

- truncated packet / path / trace hop caps (#3473)
- IdentityStore `save()` write result (#4252)
- advert payload truncation and name cap (#4253)
- STM32 blank-flash format and atomic contact swap under I/O failure (#3484)
- empty contact slots / all-zero pubkey peer handling
- UTF-8 prefix and node-name round-trip (#3485)

## Images in this package

Built with `sh build.sh build-firmware <env>` and `FIRMWARE_VERSION=v1.19.0prtest`.

| Board | Role | Env | Flash file |
| --- | --- | --- | --- |
| Heltec V3 (ESP32-S3) | repeater | `Heltec_v3_repeater` | `*-merged.bin` |
| Heltec V3 | room server | `Heltec_v3_room_server` | `*-merged.bin` |
| Heltec V3 | sensor | `Heltec_v3_sensor` | `*-merged.bin` |
| Heltec V3 | BLE companion | `Heltec_v3_companion_radio_ble` | `*-merged.bin` |
| RAK4631 (nRF52) | repeater | `RAK_4631_repeater` | `*.uf2` and `*.zip` DFU |
| RAK4631 | room server | `RAK_4631_room_server` | `*.uf2` and `*.zip` DFU |
| RAK4631 | sensor | `RAK_4631_sensor` | `*.uf2` and `*.zip` DFU |
| RAK4631 | BLE companion | `RAK_4631_companion_radio_ble` | `*.uf2` and `*.zip` DFU |
| Heltec T096 (nRF52) | repeater | `Heltec_t096_repeater` | `*.uf2` and `*.zip` DFU |
| Heltec T096 | room server | `Heltec_t096_room_server` | `*.uf2` and `*.zip` DFU |
| Heltec T096 | sensor | `Heltec_t096_sensor` | `*.uf2` and `*.zip` DFU |
| Heltec T096 | BLE companion | `Heltec_t096_companion_radio_ble` | `*.uf2` and `*.zip` DFU |

Heltec V3: flash the **merged** `.bin` at offset `0x0` (bootloader + partitions + app). Do not use the unmerged `.bin` for a fresh board.

nRF52: copy the `.uf2` to the UF2 drive (double-reset), or DFU with the `.zip`. These files are the application image only.

### Heltec T096 before you flash

dev already supports this board and its KCT8103L PA (`variants/heltec_t096`, `LoRaFEMControl.cpp`). Roles above exist on dev; nothing was ported for this test.

Your T096 is on dt267 low-power firmware (v1.19.dev, 13 Dec dt267) with bootloader `0.9.2-OTAFIX2.3-BP1.4` and TX 9 (~22 dBm through the PA).

- **Keep that bootloader.** This package does not contain a bootloader. UF2 / nrfutil DFU replaces the application only. After flash, `get bootloader.ver` should still look like `0.9.2-OTAFIX2.3-BP1.4`.
- **TX on this build:** `LORA_TX_POWER=9` is SX1262 chip power, plus ~13 dB KCT8103L gain, ~22 dBm at the antenna. That matches your current TX 9. `MAX_LORA_TX_POWER=22` is the chip max and is about **28 dBm** at the antenna. Stay at **9**. Do not set 22 unless you mean ~28 dBm, extra heat, and the legal limit for your band.
- Stored prefs survive a normal flash. If `get tx` is already 9, it should stay 9. A filesystem `erase` resets to the image default of 9. Companion load also clamps stored TX to `-9..22`.
- Do not flash Heltec V3 (ESP32-S3) images onto the T096.
- dev T096 is not the dt267 low-power fork. Sleep / GPS / display current may differ from the 13 Dec dt267 build even at the same TX 9.

## Per-fix checks

Use USB serial unless the row says companion UI. After flash, `ver` should contain `v1.19.0prtest`.

### Version (all images)

```
ver
```

Expect: `v1.19.0prtest-<hash> (Build: <date>)`.

### #3485 node name (repeater, room, or sensor)

```
set name TestNode
set name
set name bad:name
set name hello?
set name has[bracket]
set name Foo
```

Expect: first `OK`, `get name` shows `> TestNode`. Names with `[ ] \ : , ? *` reply `Error, bad chars`. Plain `Foo` is `OK`.

### #4254 exact on/off (repeater)

```
set repeat on
set repeat off
set repeat onn
set repeat 1
set allow.read.only on
set allow.read.only onn
```

Expect: `on`/`off` succeed (`OK - repeat is now ON` / `OFF`, or `OK` for allow.read.only). `onn` and `1` reply `Error, on/off`.

### #3486 region paging (repeater, room, or sensor)

```
region
```

If the map is small, one page is enough. Load extra names with `region def` until `region` ends with `\n... next:N`, then:

```
region page N
```

Expect: each page stays within the 160-byte CLI reply. A too-short `region page` replies `Err - region page <offset>`.

### #3488 sensor list (sensor image)

```
sensor list
sensor list 0
sensor list foo
sensor list 99999
```

Expect: a valid start prints `N vars` or `no custom var`. `foo` and an out-of-range start print `Err - bad start`.

### #3475 room login ACL (room server + a companion)

Default guest password is `hello`, admin `password`.

1. From a companion, log in with `hello` → read-write. Log in with `password` → admin.
2. On the room serial CLI: `set allow.read.only on`, then log in from a **new** companion with a blank password → guest, not read-write. Posting as that guest should fail.
3. As admin, `setperm <companion-pubkey-hex> 1` (READ_ONLY). Log in again with the room password `hello`. Role should stay read-only, not upgrade to read-write.

Native `test_acl_login` covers the same matrix.

### #3487 long-press confirm (BLE companion with a display)

Heltec V3, RAK4631, and T096 companions use companion-new.

1. Open the Bluetooth page. One press of the action button shows `confirm:` and does **not** toggle BLE. A second press while armed toggles it.
2. Open the hibernate/shutdown page. Same two-press confirm. Changing page cancels the arm.

### #3489 ESP32-S3 Wi-Fi + BLE (Heltec V3 BLE companion only)

This image is built with both `ENABLE_WIFI_INTERFACE` and `BLE_PIN_CODE`. Heltec V3 is ESP32-S3 without PSRAM, so the classic-BT pool is released and Wi-Fi is reserved before BLE when Wi-Fi is enabled.

1. Pair the MeshCore app over BLE (PIN `123456` unless prefs already stored a pin).
2. Enable Wi-Fi in companion prefs with a real SSID/password, reboot.
3. BLE should still pair. Wi-Fi should get an IP (serial: `connecting to ...` then `WiFi connected successfully!`).

RAK4631 and T096 are nRF52; this path is not on those images.

### #3484 contact save (BLE companion)

Add several contacts, reboot, confirm they are still there. Forced mid-write / STM32 blank-flash cases are native-only (`test_contact_save_atomic`).

### #3473 / #4252 / #4253

No on-air injector on these boards. Use native tests above. Sanity: the node still receives a full advert from another MeshCore radio and does not crash on idle RF.

### #4252 identity save (any role, weak on-device)

```
set prv.key
```

with a valid 64-byte hex key replies `OK, reboot to apply! New pubkey: ...`. Failed writes are native-only.

## Fixes not testable on these three boards

- #3476 boot splash (skipped; already on dev server UITask).
- #3484 STM32 InternalFS blank-flash format (native unit tests only; no STM32 image here).
- #3489 on RAK4631 / T096 (nRF52, no ESP32-S3 Wi-Fi+BLE controller).
- Injecting truncated LoRa frames (#3473) or truncated advert payloads (#4253).
- Forcing IdentityStore disk-full / short writes (#4252).

## Flash commands that exist here

Heltec V3 merged image (replace PORT and filename):

```
esptool.py --chip esp32s3 -p PORT write_flash 0x0 Heltec_v3_repeater-v1.19.0prtest-<hash>-merged.bin
```

nRF52 UF2: double-reset the board and copy the `.uf2` onto the USB drive.

nRF52 serial DFU (Adafruit / Heltec UF2 bootloader, including T096 `0.9.2-OTAFIX2.3-BP1.4`):

```
adafruit-nrfutil dfu serial --package RAK_4631_repeater-v1.19.0prtest-<hash>.zip -p PORT -b 115200
```
