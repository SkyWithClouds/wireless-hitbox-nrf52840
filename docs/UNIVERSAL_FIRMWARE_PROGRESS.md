# Universal Firmware Development Progress

## Current state

- Work repository: `skyzhang005/wireless-hitbox-nrf52840`
- Work branch: `feat/universal-webhid-config`
- Upstream base at takeover: `7224a1da818d38a9cbd4c1c0dea8adf7769eeb65`
- Account routing: authenticated GitHub user `skyzhang005`; all writes target this account's fork.
- Hardware validation: no SuperMini, 20cm keyboard, or PCB4_1 receiver is connected. No physical behavior is claimed as verified.

## Implemented in the current worktree

- Added a dedicated universal TX linker layout with application ending at `0xE8FFF`, config pages at `0xE9000` and `0xEA000`, and pairing pages unchanged at `0xEB000` / `0xEC000`.
- Added the C v1 header and 256-byte hardware block, IEEE CRC-32, config validation, generation-wrap selection, and a host test target.
- Added a Flash journal implementation with static buffers, range and full-coverage checks, inactive-page writes, readback verification, and commit magic written last.
- Added browser-side profile validation, C-compatible hardware encoding, layout metadata packing, profile decoding, and addressed UF2 packing with an erased Slot B.
- Added a first static configurator UI with true-scale SVG rendering, profile import/export, pin/layout editing, peripheral controls, WebHID scaffolding, and offline UF2 export.
- Added Node tests that compare the browser-produced page byte-for-byte with a C-generated 4096-byte test vector.
- Expanded the build workflow triggers and added the Node test command. CI has not yet run for these changes.

## Known incomplete work

- Universal TX is not yet selected or integrated into the firmware target. USB/VBUS dual-mode operation and WebHID firmware commands `0x01..0x07` remain to be implemented.
- TinyUSB 0.19.0 has not yet been pinned into the workflow or linked.
- Config page journal logic has not yet been exercised by cloud CI or a simulated NVMC fault-injection test.
- The web UI still needs complete selector thresholds, radio network controls, robust stream/capture handling, offline bundling, and accessibility/round-trip verification.
- Pages deployment, artifacts, universal firmware binaries, and UF2 packages have not yet been produced.
- The supplied 20cm preset notes were normalized to Chinese UTF-8. Physical pin mapping and real hardware operation remain unverified.

## Verification record

- Account and repository routing checked with `gh auth status` and `gh api user`.
- Fork created and feature branch synchronized from upstream.
- No local firmware build or unit test has been run. Per the repository plan, compilation, tests, stack checks, and packaging must run on GitHub Actions `ubuntu-latest`.
- Frozen files `receiver/bridge.c`, `receiver/supermini.ld`, `common/protocol.h`, and `common/buttons.h` have not been edited.

## Next actions

1. Push the current foundation and inspect its GitHub Actions run, fixing all test failures.
2. Integrate `ROLE_TX_UNIVERSAL`, SAFE_UNCONFIGURED behavior, USB VBUS gating, TinyUSB 0.19.0, and the complete WebHID command set.
3. Extend CI for universal image, address/UF2/hash checks, separate stack budgets, and web packaging.
4. Finish static offline app and Pages deployment, then publish artifacts and update this record with exact run links and commit IDs.
5. Run the physical acceptance checklist only when the actual hardware is available.
