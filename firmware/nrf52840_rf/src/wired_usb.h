#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "usb_config_hid.h"

// Actual USB descriptors and pure runtime helpers shared with host tests.
// Interface 0 stays the original 64-byte vendor WebHID interface (usage page
// 0xFF00, usage 1). Interface 1 is an independent standard HID Game Pad.
#define WIRED_USB_VID 0xCafeu
#define WIRED_USB_PID_LEGACY 0x5284u
#define WIRED_USB_PID_COMPOSITE 0x5285u

enum { WIRED_ITF_VENDOR=0, WIRED_ITF_GAMEPAD=1 };
enum { WIRED_VENDOR_REPORT_LEN=64, WIRED_GAMEPAD_REPORT_LEN=6 };
enum { WIRED_GAMEPAD_BUTTONS=19, WIRED_GAMEPAD_HAT_NULL=0x0f };

extern const uint8_t wired_device_desc[];
extern const uint16_t wired_device_desc_len;
extern const uint8_t wired_config_desc[];
extern const uint16_t wired_config_desc_len;
extern const uint8_t wired_vendor_report_desc[];
extern const uint16_t wired_vendor_report_desc_len;
extern const uint8_t wired_gamepad_report_desc[];
extern const uint16_t wired_gamepad_report_desc_len;

// TinyUSB HID report type values (usb.org HID 1.11): Input=1, Output=2, Feature=3.
enum { WIRED_HID_REPORT_INPUT=1, WIRED_HID_REPORT_OUTPUT=2, WIRED_HID_REPORT_FEATURE=3 };

// Only interface 0 output reports with report ID 0 may reach the vendor command
// state machine. The standard gamepad interface has no command/reboot path.
bool wired_hid_accepts_vendor_request(uint8_t instance, uint8_t report_id,
                                      uint8_t report_type, uint16_t bufsize);
// TinyUSB completion/failure callbacks carry an interface instance and report
// type; only gamepad instance 1 input transfers may touch the gamepad queue.
bool wired_hid_is_gamepad_input_event(uint8_t instance, uint8_t report_type);

// Transient per-USB-session state (vendor response/reboot request and GPIO
// probe). Reset on disconnect, suspend, resume and re-enumeration so stale
// responses or reboot requests from an old session cannot leak across mounts.
typedef struct {
    bool response_pending;
    bool reboot_pending;
    bool probing;
} wired_usb_session_t;
void wired_usb_session_reset(wired_usb_session_t *session);

// Convert the logical 23-action hitbox mask (bit order identical to the web
// fixed table: Up,Down,Left,Right,A1..A14,F1..F5) into the standard gamepad
// input report: X, Y (centered -127..127 => 0), 19 buttons, 8-way hat + pad.
void wired_gamepad_report(uint32_t logical_buttons, bool locked,
                          uint8_t out[WIRED_GAMEPAD_REPORT_LEN]);

// Non-blocking gamepad report queue state. submitted() starts an in-flight
// TinyUSB transfer; only completed() acknowledges it to the host. A failed
// transfer clears the in-flight flag but keeps pending+desired so a release
// edge is retried; callbacks after reset are ignored as stale.
typedef struct {
    uint8_t last[WIRED_GAMEPAD_REPORT_LEN];
    uint8_t inflight_report[WIRED_GAMEPAD_REPORT_LEN];
    uint8_t desired[WIRED_GAMEPAD_REPORT_LEN];
    bool have_last;
    bool inflight;
    bool pending;
} wired_gamepad_tx_t;
void wired_gamepad_tx_reset(wired_gamepad_tx_t *tx);
void wired_gamepad_tx_update(wired_gamepad_tx_t *tx,
                             const uint8_t report[WIRED_GAMEPAD_REPORT_LEN]);
void wired_gamepad_tx_submitted(wired_gamepad_tx_t *tx);
void wired_gamepad_tx_completed(wired_gamepad_tx_t *tx);
void wired_gamepad_tx_failed(wired_gamepad_tx_t *tx);
bool wired_gamepad_tx_pending(const wired_gamepad_tx_t *tx);

// Non-blocking USBD start/recovery timing, driven by a monotonic millisecond
// clock from an independent hardware timer (never RTC/LFCLK/config).
// TAKEOVER: Vbus session begins; hardware must force pull-up off and clear
//   residual USBD state, then wait DETACH_MS with D+ physically disconnected.
// INIT: detach interval elapsed; initialise TinyUSB (once ever) and enable
//   power detection. READY: hardware ready; notify TinyUSB.
// RECOVER_OFF/RECOVER_ON: single one-shot recovery when Vbus stays present and
//   the host never mounts within RECOVERY_MS; disconnect, wait DETACH_MS,
//   reconnect without re-running tusb_init. Mounting (including suspend)
//   latches the session and stops the timer; Vbus loss resets the session.
#define WIRED_USB_DETACH_MS 250u
#define WIRED_USB_RECOVERY_MS 4000u
typedef enum {
    WIRED_USB_BOOT_NONE=0,
    WIRED_USB_BOOT_TAKEOVER,
    WIRED_USB_BOOT_INIT,
    WIRED_USB_BOOT_READY,
    WIRED_USB_BOOT_RECOVER_OFF,
    WIRED_USB_BOOT_RECOVER_ON
} wired_usb_boot_action_t;
typedef enum {
    WIRED_USB_PHASE_IDLE=0,
    WIRED_USB_PHASE_DETACH,
    WIRED_USB_PHASE_ACTIVE,
    WIRED_USB_PHASE_RECOVER_DETACH
} wired_usb_boot_phase_t;
typedef struct {
    bool present, output_ready, usbd_ready, hfclk_ready;
    uint32_t now_ms;
} wired_usb_boot_inputs_t;
typedef struct {
    uint8_t phase;
    uint32_t phase_start;
    uint32_t session_start;
    bool started, ready, recovered, mounted, timer_active;
} wired_usb_boot_t;
wired_usb_boot_action_t wired_usb_boot_step(wired_usb_boot_t *boot,
                                            const wired_usb_boot_inputs_t *in);
// Mount/suspend latch: one mount forbids recovery for this Vbus session and
// releases the timer. Cleared only when Vbus disappears.
void wired_usb_boot_note_mounted(wired_usb_boot_t *boot);
// tusb_init failed: return to the detach wait and retry later, no recovery used.
void wired_usb_boot_init_failed(wired_usb_boot_t *boot, uint32_t now_ms);

// Telemetry is sampled only after USB enumeration (mounted and not suspended)
// and never while configuration is invalid. The 5 s cadence starts from the
// first post-enumeration sample; a failed sample never blocks USB servicing.
bool wired_telemetry_should_sample(bool usb_active, bool config_valid, bool have_sample,
                                   uint32_t now_us, uint32_t sampled_us);
void wired_telemetry_finalize(telemetry_t *t, uint8_t battery, bool config_valid,
                              bool internal_vddh, bool usb_present, bool sample_valid,
                              bool have_sample, uint32_t age_ms);

// XUSB uses a dedicated PID so Windows never reuses the HID-only binding.
#define XUSB_REPORT_LEN 20
extern const uint8_t xusb_device_desc[18], xusb_config_desc[81], xusb_compat_id[40];
void xusb_report(const uint8_t pad[WIRED_GAMEPAD_REPORT_LEN], uint8_t out[XUSB_REPORT_LEN]);
