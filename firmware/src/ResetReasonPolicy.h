#pragma once
// v90: readable names for esp_reset_reason() (numbers as in esp_reset_reason_t), host-testable.
// Logged at boot as "[BOOT] senaste omstart: ..." and sent in /api/status, because the
// panic lines themselves are often lost when the USB serial reconnects after a crash.
namespace ResetReasonPolicy {
inline const char* name(int reason) {
  switch (reason) {
    case 1: return "power_on";
    case 2: return "external_pin";
    case 3: return "software";
    case 4: return "panic";
    case 5: return "interrupt_watchdog";
    case 6: return "task_watchdog";
    case 7: return "other_watchdog";
    case 8: return "deep_sleep";
    case 9: return "brownout";
    case 10: return "sdio";
    case 11: return "usb";
    case 12: return "jtag";
    case 13: return "efuse";
    case 14: return "power_glitch";
    case 15: return "cpu_lockup";
    default: return "unknown";
  }
}
// True for resets the robot did not ask for (crash, watchdog, power dip).
inline bool unexpected(int reason) { return reason == 4 || reason == 5 || reason == 6 || reason == 7 || reason == 9 || reason == 14 || reason == 15; }
}  // namespace ResetReasonPolicy
