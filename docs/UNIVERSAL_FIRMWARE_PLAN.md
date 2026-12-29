# Universal nRF52840 Hitbox Firmware & HTML Configurator Plan

> **Document Purpose**: Self-contained, cross-PC / cross-account engineering plan for building a **universal `SuperMini nRF52840` TX firmware** configured via a **static HTML WebHID + Offline `.uf2` configurator**, while keeping 100% wire compatibility with the frozen `PCB4_1` 8 kHz receiver (`SkyWithClouds/wireless-hitbox-at32f405`).
>
> **Execution Rule**: ALL firmware compilation, unit tests, static stack checks, and artifact packaging MUST run in the cloud on **GitHub Actions (`ubuntu-latest`)** — never assume a local `arm-none-eabi-gcc` toolchain.

---

## 0. Mandatory `gh` Account Auto-Detection & Cloud Repo Setup

Any AI agent executing this plan on any computer or GitHub account MUST run this check first before cloning or pushing:

### PowerShell (Windows)

```powershell
gh auth status
$login = (gh api user --jq .login).Trim()
if (-not $login) { throw "gh CLI is not authenticated. Run 'gh auth login' first." }
Write-Output "GH_LOGIN=$login"

$upstream = "SkyWithClouds/wireless-hitbox-nrf52840"
if ($login -eq "SkyWithClouds") {
    $targetRepo = $upstream
} else {
    gh repo view "$login/wireless-hitbox-nrf52840" *> $null
    if ($LASTEXITCODE -ne 0) {
        gh repo fork $upstream --clone=false
        if ($LASTEXITCODE -ne 0) {
            throw "Fork failed; clone $upstream, create $login/wireless-hitbox-nrf52840, and push branches there."
        }
    }
    $targetRepo = "$login/wireless-hitbox-nrf52840"
}
Write-Output "TARGET_REPO=$targetRepo"

$work = Join-Path $env:TEMP "wireless-hitbox-nrf52840"
if (Test-Path $work) { Remove-Item -Recurse -Force $work }
gh repo clone $targetRepo $work
git -C $work checkout feat/universal-webhid-config
```

### Bash (Linux / macOS)

```bash
gh auth status
LOGIN="$(gh api user --jq .login | tr -d '\r\n')"
UPSTREAM="SkyWithClouds/wireless-hitbox-nrf52840"
if [ "$LOGIN" = "SkyWithClouds" ]; then
  TARGET_REPO="$UPSTREAM"
else
  gh repo view "$LOGIN/wireless-hitbox-nrf52840" >/dev/null 2>&1 || gh repo fork "$UPSTREAM" --clone=false
  TARGET_REPO="$LOGIN/wireless-hitbox-nrf52840"
fi
echo "TARGET_REPO=$TARGET_REPO"
WORK="$(mktemp -d)/wireless-hitbox-nrf52840"
gh repo clone "$TARGET_REPO" "$WORK"
git -C "$WORK" checkout feat/universal-webhid-config
```

- When `$LOGIN != SkyWithClouds`, perform ALL pushes, GitHub Actions runs, Artifacts downloads, and GitHub Pages deployments exclusively inside `$LOGIN/wireless-hitbox-nrf52840`.
- Never clone this firmware repo inside the hardware workspace root `D:\SoftworkWork\Project\nrf52840`.
- Note: if `workflow` checks out `SkyWithClouds/wireless-hitbox-at32f405` as a peer parity check, that repo is public and read-only (`persist-credentials: false`).

---

## 1. Branch Topology & Hard Compatibility Invariants

| Branch | Purpose | CI Deliverables |
| :--- | :--- | :--- |
| `main` | Frozen V2 baseline (`promicro` 17-key TX + `PCB4_1` RX bridge, commit `9c21459`) | `v2_rx_nrf52840_bridge.uf2`, `v2_tx_nrf52840.uf2` |
| `feat/20cm-nrf-temp` | Temporary compile-time profile (`boards/20cm_nrf/board_config.h`) to bring up `20cm-无线nrf` immediately | `v2_tx_nrf52840_20cm.uf2` (plus untouched baseline artifacts) |
| `feat/universal-webhid-config` | Universal TX firmware + 4 KB A/B Flash config journal + TinyUSB WebHID + static HTML configurator + offline `.uf2` packager + JSON Schema & presets | `v2_tx_nrf52840_universal.{elf,bin,hex,uf2}`, WebHID HTML app (GitHub Pages / artifact), untouched `v2_rx_nrf52840_bridge.uf2` |

### Hard Invariants (DO NOT BREAK)

1. **Peer Protocol Parity** (verified by CI `cmp` against `SkyWithClouds/wireless-hitbox-at32f405` commit `2366df7d631b26841bbd829e3475f6f3b23a3181`):
   - `common/protocol.h` (12-byte packed frame, magic `0xA5`, CRC-8/MAXIM, version `1`)
   - `tests/test_protocol.c`
   - `common/buttons.h` (23-bit button contract: `0..3` U/D/L/R, `4..17` A1..A14, `18..22` F1..F5)
   - `docs/BUTTONS.md`
2. **RX Bridge Freeze**:
   - Do NOT modify `receiver/bridge.c` or `receiver/supermini.ld`.
   - `v2_rx_nrf52840_bridge.uf2` SHA-256 MUST stay `baea38220f11227931ecb791569636f9f6da162a2b7adbc3214a1cbf275c7daf`.
   - `P0.13` on `PCB4_1` RX bridge MUST NEVER be driven low.
3. **Tournament / CPT Compliance**:
   - Built-in CPT SOCD cleaning (neutral by default; optional modes only if still tournament-clear and explicitly documented; **NO hardware macros and NO Turbo/rapid-fire**).
4. **Zero Latency Overhead on Battery**:
   - When `VBUS == 0` (battery wireless operation), `NRF_USBD` MUST remain completely disabled and unclocked. Run pure bare-metal 2 Mbps rapid-ramp RF (`RADIO_MODECNF0_RU_Fast`, 3-channel burst, 160 µs spacing) + eager 0 ms debounce + RTC/GPIOTE sleep.
5. **Bootloader Layout**:
   - Target `SuperMini nRF52840` Adafruit UF2 Bootloader (`S140 v6`, app start `0x26000`, family ID `0xADA52840`, bootloader owns `0xFE000` and `0xFF000`).

---

## 2. Flash Partition Map & 4 KB A/B Config Journal

Use a dedicated linker script `receiver/supermini_tx_universal.ld` for the universal TX image (keep `receiver/supermini.ld` untouched for the frozen RX bridge and baseline TX):

```text
0x000000 .. 0x025FFF   MBR + SoftDevice S140 v6 (owned by Adafruit UF2 Bootloader)
0x026000 .. 0x0E8FFF   Universal TX Firmware Application (LENGTH = 0x0C3000, 780 KB)
0x0E9000 .. 0x0E9FFF   __config_a : Universal Board Config Slot A (4 KB page)
0x0EA000 .. 0x0EAFFF   __config_b : Universal Board Config Slot B (4 KB page)
0x0EB000 .. 0x0EBFFF   __network_a: Radio Pairing Slot A (4 KB page, existing format)
0x0EC000 .. 0x0ECFFF   __network_b: Radio Pairing Slot B (4 KB page, existing format)
0x0ED000 .. 0x0FDFFF   Reserved / unused
0x0FE000 .. 0x0FFFFF   Bootloader settings / MBR params (owned by Adafruit UF2 Bootloader)
```

Linker assertions required in `receiver/supermini_tx_universal.ld`:
- `ASSERT(__config_a == 0xE9000 && __config_b == 0xEA000, "config page layout")`
- `ASSERT(__network_a == 0xEB000 && __network_b == 0xEC000, "network page layout")`
- `ASSERT(_ebss + 4096 <= _estack, "RAM overflow including 4 KB TX stack")`

### Exact 4096-Byte Config Page Binary Layout (Little-Endian)

#### Header (`0x000 .. 0x01F`, 32 bytes)

```c
#define CONFIG_MAGIC       UINT32_C(0x31434248) /* "HBC1" */
#define CONFIG_SCHEMA_VER  1u
#define CONFIG_HW_LEN      256u
#define CONFIG_LAYOUT_MAX  3808u /* 32 + 256 + 3808 == 4096 */

typedef struct {
    uint32_t magic;          /* 0x00: Written LAST during commit for power-cut safety */
    uint16_t schema_ver;     /* 0x04: 1 */
    uint16_t hw_len;         /* 0x06: 256 (sizeof(universal_hw_cfg_t)) */
    uint32_t generation;     /* 0x08: Monotonic counter (mod 2^32 newest wins) */
    uint16_t layout_len;     /* 0x0C: Actual UTF-8 byte length of compact layout JSON (0..3808) */
    uint16_t flags;          /* 0x0E: Reserved bitflags (0 for v1) */
    uint32_t crc32_payload;  /* 0x10: IEEE CRC-32 over bytes [0x020 .. 0x120 + layout_len) */
    uint8_t  reserved[12];   /* 0x14..0x1F: Zeroed */
} config_hdr_t;
_Static_assert(sizeof(config_hdr_t) == 32, "config header must be 32 bytes");
```

#### Fixed Hardware Block (`0x020 .. 0x11F`, 256 bytes)

MCU reads this directly without parsing JSON:

```c
typedef struct {
    int8_t   keys[23];         /* 0x00..0x16: GPIO index 0..47 (P0.n=n, P1.n=32+n) or -1 (PIN_NONE) */
    uint8_t  layer[23];        /* 0x17..0x2D: enum binding (0..8) for SPECIAL mode */
    uint8_t  pull;             /* 0x2E: 0=EXTERNAL_PULLUP, 1=INTERNAL_PULLUP */
    uint8_t  lf_xtal;          /* 0x2F: 0=internal LFRC, 1=32.768kHz XTAL (auto-RC if P0.00/01 used) */
    uint32_t normal_mask;      /* 0x30..0x33: 23-bit mask of active normal-layer buttons */
    int8_t   sda_pin;          /* 0x34: I2C SDA GPIO or -1 */
    int8_t   scl_pin;          /* 0x35: I2C SCL GPIO or -1 */
    uint8_t  oled_panel;       /* 0x36: 0=SSD1306, 1=SH1106 */
    uint8_t  oled_addr;        /* 0x37: 7-bit I2C addr (e.g. 0x3C) or 0 */
    int8_t   rgb_pin;          /* 0x38: WS2812/SK6812 DIN GPIO or -1 */
    uint8_t  rgb_count;        /* 0x39: 0..48 */
    uint8_t  rgb_pixel_bytes;  /* 0x3A: 3 (GRB) or 4 (GRBW) */
    uint8_t  rgb_max_ma;       /* 0x3B: Current limit ceiling (1..120 mA, 0 -> default 120) */
    int8_t   extvcc_en_pin;    /* 0x3C: Power gate GPIO (typically 13 = P0.13) or -1 */
    uint8_t  selector_mode;    /* 0x3D: 0=NO_SELECTOR, 1=ANALOG_SELECTOR, 2=GPIO_SELECTOR */
    int8_t   mode_ain_pin;     /* 0x3E: AIN-capable GPIO or -1 */
    int8_t   lock_pin;         /* 0x3F: Active-low lock switch GPIO or -1 */
    int8_t   special_pin;      /* 0x40: Active-low special-layer switch GPIO or -1 */
    uint8_t  battery_mode;     /* 0x41: 0=INTERNAL_VDDH, 1=EXTERNAL_AIN */
    int8_t   battery_pin;      /* 0x42: AIN-capable GPIO or -1 */
    uint8_t  socd_mode;        /* 0x43: 0=neutral, 1=up_priority, 2=last_win (default 0) */
    uint16_t normal_max_mv;    /* 0x44..0x45 */
    uint16_t special_min_mv;   /* 0x46..0x47 */
    uint16_t special_max_mv;   /* 0x48..0x49 */
    uint16_t lock_min_mv;      /* 0x4A..0x4B */
    uint16_t valid_max_mv;     /* 0x4C..0x4D */
    uint16_t battery_div_num;  /* 0x4E..0x4F */
    uint16_t battery_div_den;  /* 0x50..0x51 */
    uint8_t  debounce_ms;      /* 0x52: Eager lockout ms (1..10, default 5) */
    uint8_t  deep_sleep_min;   /* 0x53: Idle minutes before deep wait (0=never, default 5) */
    uint8_t  reserved[172];    /* 0x54..0xFF: Must be zero */
} universal_hw_cfg_t;
_Static_assert(sizeof(universal_hw_cfg_t) == 256, "hw cfg must be 256 bytes");
```

#### Layout JSON Blob (`0x120 .. 0xFFF`, up to 3808 bytes)

- Compact UTF-8 JSON containing **only geometry & display metadata** (`meta`, `layout`, and per-key `id/label/x/y/shape/d/w/h/rot` aligned by button index/slot).
- Protected by `crc32_payload` in the header.
- **MCU never parses JSON** — it stores and returns this blob verbatim over WebHID so plugging the keyboard into any new PC immediately reconstructs the exact true-scale SVG board view!
- Bytes from `0x120 + layout_len` to `0xFFF` remain `0xFF` (erased state).

#### Power-Cut-Safe Commit Algorithm (reuse `pairing.c` pattern)

1. Snapshot both `pages[0]` (`0xE9000`) and `pages[1]` (`0xEA000`) into RAM word-by-word via `volatile uint32_t *` (no UB across NVMC writes).
2. Validate both slots (`magic == CONFIG_MAGIC`, `schema_ver == 1`, `hw_len == 256`, `layout_len <= 3808`, IEEE CRC-32 matches payload, and `board_valid(&hw_as_tx_board, NULL)` passes).
3. Select the valid slot with newer monotonic `generation` (unsigned wrap check: `delta = b.generation - a.generation; return delta && delta < 0x80000000u ? 1 : 0`).
4. To write a new config:
   - Choose the **inactive** slot (`dst = active == 0 ? pages[1] : pages[0]`).
   - Erase `dst` page (`4096 B`).
   - Write payload (`0x020 .. 0x120 + layout_len`) in 32-bit aligned words and verify readback.
   - Write header words `1..7` (`schema_ver`, `hw_len`, `generation`, `layout_len`, `flags`, `crc32_payload`, `reserved`) and verify.
   - Write header word `0` (`magic = CONFIG_MAGIC`) **LAST**, then read back and verify entire slot CRC-32.
5. Regular firmware-only UF2 updates occupy `0x26000..0xE8FFF` and NEVER touch `0xE9000..0xECFFF`, so both board config and radio pairing survive firmware upgrades.

---

## 3. Safe Unconfigured State & Dual-End Hardware Safety Checks

### `SAFE_UNCONFIGURED` Mode

If neither Slot A nor Slot B contains a valid, `board_valid()`-passing configuration:
- Set **all GPIOs** to `INPUT_Disconnect`, `Pull = Disabled` (except leaving `P0.18/nRESET` and SWD untouched).
- Do **NOT** force `P0.13` low or high unless explicitly configured (prevents surprising external loads).
- Disable RF TX completely (do not transmit phantom buttons or waste battery).
- Keep USB WebHID alive whenever `VBUS` is present so the user can import/save a profile or enter `LIVE_MONITOR` to probe raw GPIOs.

### Dual-End Validation Rules (enforced identically in HTML JS and C `board_valid()`)

1. All non-`-1` GPIOs (`keys[0..22]`, `sda_pin`, `scl_pin`, `rgb_pin`, `extvcc_en_pin`, `mode_ain_pin`, `lock_pin`, `special_pin`, `battery_pin`) MUST be in `0..47` and **strictly unique**.
2. Reject `P0.18` (pin 18) whenever `NRF_UICR->PSELRESET[0/1] < 48` (and reject any pin claimed by active `PSELRESET`).
3. Reject `P0.00`/`P0.01` when `lf_xtal == 1` (or clearly warn & auto-fallback to internal LFRC).
4. Analog pins (`mode_ain_pin`, `battery_pin`) MUST belong to `{P0.02, P0.03, P0.04, P0.05, P0.28, P0.29, P0.30, P0.31}` (`AIN0..AIN7`).
5. I²C consistency: `sda_pin == -1` iff `scl_pin == -1`; valid `oled_panel` (`0..1`) and 7-bit `oled_addr` (`0x08..0x77`).
6. RGB consistency: `rgb_pin == -1` iff `rgb_count == 0`; `rgb_count <= 48`; `rgb_pixel_bytes` in `{3, 4}`; `rgb_max_ma <= 120`.
7. Selector consistency: `ANALOG_SELECTOR` requires `mode_ain_pin != -1` and strictly ordered `normal_max < special_min <= special_max < lock_min < valid_max <= 3600`; `GPIO_SELECTOR` requires at least one of `lock_pin` / `special_pin`.
8. NFC pins (`P0.09`, `P0.10`): if any valid config uses pin 9 or 10 and `NRF_UICR->NFCPINS` protect bit is set, clear it in NVMC and perform a single automatic reset.
9. Double-check `debounce_ms` in `1..10`, `socd_mode` in `0..2`, `layout_len <= 3808`.

---

## 4. Dual-Mode Runtime & TinyUSB (`0.19.0`) WebHID Protocol

### Power / Mode Switching

- Pin dependency: reuse **`hathach/tinyusb` ref `0.19.0`** (already verified in `wireless-hitbox-at32f405` CI!).
- Check `NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk` at boot and via `POWER_CLOCK_IRQHandler` (`EVENTS_USBDETECTED` / `EVENTS_USBREMOVED`).
- **`VBUS == 0` (Battery)**: Do NOT call `tusb_init()`; ensure `NRF_USBD->ENABLE = 0`. Run pure bare-metal 2 Mbps RF + eager debounce + sleep.
- **`VBUS == 1` (USB Connected)**: Enable `HFCLK` crystal, run `tusb_init()` with a **single Vendor HID interface** (`Usage Page 0xFF00`, 64-byte Interrupt IN & 64-byte Interrupt OUT, no report ID). Pause deep sleep while USB is mounted. Continue reading physical keys so `LIVE_MONITOR` works in real time; optionally continue RF TX only when configured and valid.
- **Memory Budget**: Place the 4096-byte config staging buffer and 64-byte HID buffers in **static `.bss`** (NEVER on stack!). Raise `stack_budget.py` limit for `v2_tx_nrf52840_universal.elf` to **`4096` bytes** while keeping `v2_rx_nrf52840_bridge.elf` at **`2048` bytes**.

### WebHID Frame Format (64 Bytes Fixed, Little-Endian)

Request (Host → Device, 64 B): `[cmd: u8, seq: u8, offset: u16, len: u16, payload: u8[58]]`
Response (Device → Host, 64 B): `[cmd|0x80: u8, seq: u8, status: u8, reserved: u8, len: u16, payload: u8[58]]`

Status codes: `0=OK`, `1=ERR_LEN`, `2=ERR_CRC`, `3=ERR_INVALID_BOARD`, `4=ERR_FLASH`, `5=ERR_BAD_CMD`, `6=ERR_BUSY`.

| Cmd | Name | Payload (Host → Device) | Response Payload (Device → Host) |
| :---: | :--- | :--- | :--- |
| `0x01` | `GET_INFO` | empty | `fw_ver[3]`, `schema_ver(u16)`, `state(u8: 0=unconfigured, 1=active)`, `generation(u32)`, `hw_len(u16)`, `layout_len(u16)`, `max_page(u16=4096)`, `net_base(u32)`, `net_prefix(u8)`, `net_ch[3]`, `battery_pct(u8)`, `pselreset_mask_lo/hi` |
| `0x02` | `READ_CFG_CHUNK` | `offset(u16)`, `len(u16<=58)` | Verbatim bytes from active RAM snapshot of `[0x020 .. 0x120 + layout_len)` (or `ERR_INVALID_BOARD` if unconfigured) |
| `0x03` | `WRITE_CFG_BEGIN` | `sub=0`, `total_len(u16 = 256 + layout_len)`, `crc32(u32)` | `OK` (clears `.bss` staging buffer, sets expected length & CRC) |
| `0x03` | `WRITE_CFG_CHUNK` | `sub=1`, `offset(u16)`, `len<=56`, bytes | `OK` (copies into `.bss` staging buffer with bounds check) |
| `0x03` | `WRITE_CFG_COMMIT` | `sub=2` | Validates `crc32` + `board_valid()`, performs power-cut-safe write to inactive A/B page, reads back & verifies, reloads runtime config, returns `OK` + new `generation(u32)` |
| `0x04` | `LIVE_MONITOR` | `mode(u8: 0=stop, 1=poll/stream)` | `logical_keys(u32)` (23-bit post-debounce), `raw_gpio_p0(u32)`, `raw_gpio_p1(u16)`, `selector_mode(u8)`, `battery_pct(u8)` — powers real-time SVG key highlighting AND "click button → press physical switch to auto-bind GPIO" |
| `0x05` | `REBOOT_UF2` | magic `0x57424842` | Replies `OK`, delays ~20 ms, writes `NRF_POWER->GPREGRET = 0x57`, calls `NVIC_SystemReset()` (Adafruit UF2 Bootloader entry) |
| `0x06` | `ERASE_CFG` | magic `0x45524153` | Erases both `0xE9000` & `0xEA000`, resets state to `SAFE_UNCONFIGURED`, returns `OK` |
| `0x07` | `RADIO_NET` | `sub=0` get / `sub=1` set (`base(u32)`, auto-derived via `network_for()` or explicit `prefix+ch[3]`) | Active `base(u32)`, `prefix(u8)`, `ch[3]`, `generation(u32)` |

---

## 5. Static HTML Configurator (`web/`) + Offline `.uf2` Exporter + AI Workflow

Host as a zero-dependency (vanilla ES modules + inline SVG) static web app deployable to **GitHub Pages** and downloadable as an offline folder from Actions Artifacts.

### Core Features

1. **Profile Import / Export (`hitbox-profile/v1`)**:
   - Schema: `schemas/hitbox-profile-v1.schema.json` (on branch `feat/universal-webhid-config`).
   - Import any `.json` file (drag-and-drop or file picker) with live validation errors highlighting exact conflicting pins or invalid fields.
   - Built-in presets: `profiles/20cm_nrf.json` (19-key `200×100 mm R3`) and `profiles/promicro_17key.json` (17-key Tianren).
   - Export current profile back to formatted `.json`.
2. **True-Scale SVG Board Renderer**:
   - Renders `layout.board` (`width × height`, `corner_radius`), optional `layout.cutouts` (battery slot, switch cutout), optional `layout.oled_box`, and every key (`circle` with `d` or `rect` with `w/h/rot`) at exact millimeter scale (`origin: "top-left"`, `+X` right, `+Y` down).
   - Click any key on the SVG to edit its `id`, `label`, `gpio` (`P0.00`..`P1.15` or `NONE`), `action` (`UP`/`DOWN`/`LEFT`/`RIGHT`/`A1..A14`/`F1..F5`), `layer` (SPECIAL binding), and physical coordinates/shape.
   - Optional panel editor for peripherals (`oled`, `rgb`, `extvcc_en`, `selector`, `battery`, `socd_mode`, `debounce_ms`, `deep_sleep_min`, `lf_xtal`).
3. **WebHID Direct Mode** (Chrome / Edge):
   - Connect → `GET_INFO` → auto-read config & geometry from keyboard Flash (`READ_CFG_CHUNK`) → render exact physical board on any PC.
   - Save to keyboard (`WRITE_CFG_BEGIN` → `CHUNK` → `COMMIT`) → automatic readback verification against sent bytes.
   - `LIVE_MONITOR` toggle: highlights pressed keys in real time + **"Capture GPIO"** button (click a logical button in SVG, press the physical switch, auto-assign the detected GPIO!).
   - One-click **Reboot to UF2** and **Radio Net / Pairing ID** sync.
4. **Offline Complete `.uf2` Exporter** (works even without WebHID / Firefox / blank board!):
   - Loads `v2_tx_nrf52840_universal.bin` (bundled next to `index.html` or uploaded by user).
   - Validates the active `hitbox-profile/v1` JSON, packs the 4096-byte Config Slot A page (`generation = 1`, IEEE CRC-32, `magic = 0x31434248`).
   - Emits a single valid UF2 file (family ID `0xADA52840`, 512 B blocks, 256 B payload/block) containing:
     1. App binary at `0x00026000 ..`
     2. **Config Slot A at `0x000E9000 .. 0x000E9FFF`** (`generation = 1`)
     3. **Erased (`0xFF`) Config Slot B at `0x000EA000 .. 0x000EAFFF`** *(CRITICAL: prevents a stale Slot B with a higher `generation` number from overriding the newly flashed offline config!)*
   - User drags the generated `.uf2` straight onto the `NICENANO` / `SUPERMINI` UF2 drive.
5. **"Copy AI Conversion Prompt" Button**:
   - Copies a concise prompt template containing the `hitbox-profile/v1` JSON Schema summary and coordinate convention (`top-left`, `mm`, `+Y down`), so the user can paste any PCB `layout_spec.json`, KiCad/LCEDA placement CSV, or schematic pin table into an AI chat and get an immediately importable `.json`.

---

## 6. Phased Implementation Checklist & Verification Gates

### Phase 1 — Starter Specs (DONE on `feat/universal-webhid-config`)
- [x] `docs/UNIVERSAL_FIRMWARE_PLAN.md`
- [x] `schemas/hitbox-profile-v1.schema.json`
- [x] `profiles/20cm_nrf.json`
- [x] `profiles/promicro_17key.json`

### Phase 2 — Config Journal & Shared Validation (C + Host Tests)
- [ ] Add `receiver/supermini_tx_universal.ld` (leave `supermini.ld` untouched).
- [ ] Add `firmware/nrf52840_rf/src/universal_cfg.h` & `universal_cfg.c` (`config_hdr_t`, `universal_hw_cfg_t`, IEEE CRC-32, power-cut-safe A/B journal read/write/verify, `universal_to_tx_board()`).
- [ ] Add host unit tests (`tests/universal_cfg.c`): roundtrip pack/unpack, `sizeof` asserts, CRC corruption rejection, power-cut (missing `magic` on newer slot falls back to older slot), generation wraparound, duplicate/out-of-range/invalid-AIN rejection, `SAFE_UNCONFIGURED` state.

### Phase 3 — Universal Dual-Mode Firmware (`ROLE_TX_UNIVERSAL`)
- [ ] Refactor `tx.c` / `tx_io.c` / `ui.c` to read from mutable active `tx_board_t` loaded via `universal_cfg_load()` instead of compile-time `extern const tx_board_t tx_board` when `-DTX_UNIVERSAL=ON` (keep compile-time mode intact for `promicro`/`minimal`/`20cm_nrf`).
- [ ] Implement `SAFE_UNCONFIGURED` (all GPIOs isolated, no RF TX, USB active).
- [ ] Integrate `hathach/tinyusb` (`0.19.0`) Vendor HID interface (`usb_config_hid.c`, `tusb_config.h`, descriptors, `USBD_IRQHandler`, `POWER_CLOCK_IRQHandler` VBUS gating) with commands `0x01..0x07` and static `.bss` staging buffer.
- [ ] Enforce `VBUS == 0` ⇒ `NRF_USBD` disabled & battery sleep path unchanged.

### Phase 4 — Static HTML Configurator & Node.js Tests
- [ ] Build `web/index.html`, `web/style.css`, `web/app.mjs`, `web/schema.mjs`, `web/uf2_pack.mjs`, `web/webhid.mjs`, `web/svg_view.mjs`.
- [ ] Add `tests/web_universal_test.mjs`: validate `profiles/20cm_nrf.json` and `profiles/promicro_17key.json`, pack/parse 4096-byte page matching exact C test vectors, verify UF2 block headers/CRC/addresses (`0x26000`, `0xE9000`, erased `0xEA000`), verify dual-end error rejections.

### Phase 5 — Cloud CI & GitHub Pages Verification Gates
- [ ] Extend `.github/workflows/build-nrf52840.yml` (on `feat/universal-webhid-config`):
  - Keep ALL existing peer parity, `ctest`, `v2_rx_nrf52840_bridge.uf2` pinned SHA-256 check, and `stack_budget.py` (`2048 B` for RX bridge & baseline TX) untouched.
  - Checkout `hathach/tinyusb` pinned at `0.19.0` into `deps/tinyusb`.
  - Build `v2_tx_nrf52840_universal.{elf,bin,hex,uf2}` with `-DTX_UNIVERSAL=ON`, run `verify_image.py` (`0x26000 0xE9000 0xADA52840`) and `stack_budget.py` (`4096 B` budget).
  - Run `node --test tests/web_universal_test.mjs`.
  - Upload artifacts: `v2_tx_nrf52840_universal` and `web-configurator` (bundling `v2_tx_nrf52840_universal.bin` for zero-setup offline `.uf2` export).
- [ ] Add `.github/workflows/pages-configurator.yml` to publish `web/` + `schemas/` + `profiles/` + latest `v2_tx_nrf52840_universal.bin` to GitHub Pages.
- [ ] Bench acceptance on `20cm-无线nrf` + `PCB4_1`:
  1. Blank flash → confirm `SAFE_UNCONFIGURED`, zero shorted pins, WebHID opens cleanly.
  2. Import `profiles/20cm_nrf.json` via WebHID → Save → Readback matches byte-for-byte → unplug USB → flip `SW_PWR` ON → test all 19 keys + SOCD + 150 ms link-loss release on `PCB4_1`.
  3. Erase config → flash offline-exported `.uf2` (containing `0x26000` + `0xE9000` + erased `0xEA000`) → verify instant 19-key wireless operation and exact SVG readback on a second PC.
