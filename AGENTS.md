# AGENTS.md — `wireless-hitbox-nrf52840`

You are working directly inside **`SkyWithClouds/wireless-hitbox-nrf52840`**.
All development, building, testing, and artifact packaging must run on GitHub (`ubuntu-latest` GitHub Actions), not via local manual builds.

## Companion Repository & Shared Protocol Parity
- Companion repo: `SkyWithClouds/wireless-hitbox-at32f405`
- **`common/protocol.h`** and **`tests/test_protocol.c`** MUST remain **byte-for-byte compatible** with the AT32 repository (`HITBOX_PROTOCOL_VERSION = 1`, `SPI_FRAME_SIZE = 12`, `PACKET_MAGIC_BYTE = 0xA5`, CRC-8/MAXIM). Do NOT change wire layout, bitfields, or CRC polynomial without coordinating both repos.

## Frozen Hardware & Electrical Laws (Read `docs/SPEC_OVERVIEW.md` first)
1. **RX Bridge (`ROLE_RX_BRIDGE`, `PCB4_1` frozen)**:
   - **CRITICAL LAW**: **NEVER drive `P0.13` LOW** in firmware (keep HIGH or Hi-Z input). `P0.13` controls the `SuperMini` onboard `ME6217` 3.3V regulator that powers both `nRF52840` and `AT32F405`.
   - `SPIS` Slave (≤ 8 MHz) pinout: `CS_N = P0.17`, `SCK = P0.20`, `MISO = P0.22`, `MOSI = P0.24`.
   - Handshake pins: `RF_IRQ (out) = P1.00`, `SYNC_SOF (in) = P0.11`, `RST = P0.18`.
   - Do NOT reassign or swap any `PCB4_1` pin.
2. **TX Integrated (`ROLE_TX_INTEGRATED`, DSH-01 P1 baseline)**:
   - 18 Kailh Choc V1 main switches on GPIO with external `4.7k-10kΩ` hardware pull-ups and **Eager 0 ms debounce**.
   - 5 rear-right `EVQP1K05M` function keys via 8-bit GPIO expander (+ IRQ) + physical `TOURNAMENT_LOCK` + battery ADC.
   - Lock and document the full `SuperMini nRF52840` TX pinout table in `docs/` before finalizing TX code.
   - **CPT Tournament Compliance**: Built-in CPT SOCD cleaning (Left+Right=Neutral, Up+Down=Neutral). **NO hardware macros and NO Turbo/rapid-fire**.
3. **RF Physical Layer**:
   - `RADIO_MODE_MODE_Nrf_2Mbit` (2 Mbps), `NRF_RADIO->MODECNF0 |= RADIO_MODECNF0_RU_Fast` (40 µs ramp-up).
   - Event-driven 2–3 packet bursts across 2–3 non-Wi-Fi-overlapping channels (~120 µs inter-frame gap); low-rate heartbeat + low-power sleep when idle.

## Build Targets & CI Requirements
- Target bootloader: `SuperMini nRF52840` Adafruit UF2 Bootloader (`0x26000` app offset) — output `.uf2`, `.hex`, `.bin`.
- Deliverables: `v2_rx_nrf52840_bridge.uf2` and `v2_tx_nrf52840.uf2`.
- Extend `.github/workflows/build-nrf52840.yml` so every push runs `tests/test_protocol.c` AND builds both UF2 targets on `ubuntu-latest`, uploading downloadable Artifacts. Keep the workflow green on every commit.

## PCB4_1 USB stack decision

J1 OTGHS1 uses CherryUSB Device. J2 OTGFS1 on PA11/PA12 uses TinyUSB Host with DWC2 FIFO interrupts and DMA disabled. PC mode gates the FS controller clock, disables its NVIC interrupt and holds PA8 low. Only console mode with PA9 high can enable J2. PA9 falling disconnects J1 and clears PA8. Initial bench acceptance uses a PC for both negotiated speeds. Console and authenticator compatibility require separate evidence.
