# Advertising diagnostics (experimental branch)

This branch targets ESPHome 2026.4+ callback dispatch and has been developed
against the ESPHome 2026.11.0 source. Native ESP32 Bluetooth is required.
It is intended for testing with a passive BLE tracker/BTHome proxy or a
dedicated fireplace controller. Do not combine it with a BLE server, BLE
beacon, or another component that also owns the legacy advertising set.

The existing public Bluetooth MAC, button command bytes, 0x05 trailer,
per-button duration (default 250 ms) and send_command(cmd, duration_ms)
interface are unchanged. A single Dimplex component instance is supported.

```yaml
external_components:
  - source: github://Adam1986/esphome-dimplex-optimyst-alternative@feature/advertising-diagnostics
    components: [dimplex_optimyst]
    refresh: 0s

esp32_ble:
  io_capability: none

dimplex_optimyst:
  - id: inset_fire
    tx_power: 18dBm       # optional; omit to keep existing controller setting
    min_interval: 20ms   # original 0x20 advertising interval
    max_interval: 40ms   # original 0x40 advertising interval
```

Keep the existing early Bluetooth-only MAC override in the device YAML.
TX power is requested before each command; the controller's reported index
is not a measurement of radiated RF power. Values above 9 dBm require a native controller supporting the corresponding
ESP-IDF enum (such as ESP32-C3). Hardware-specific power limits
and applicable regulatory limits still apply.

## What the logs mean

- Raw advertising data configured successfully: GAP data configuration completed.
- Advertising START confirmed: the stack reported successful advertising
  start; the requested command duration now begins.
- Advertising STOP confirmed: the stack reported successful stop.
- A rejection or a missing completion is reported explicitly. A timeout or
  uncertain stop latches a fault until BLE is disabled/re-enabled or the ESP
  is restarted. Commands while busy/faulted are rejected, not replayed.

These are controller/stack confirmations, not proof of packet reception or
fireplace state. The fireplace has no command acknowledgement. Keep an eye on
the actual appliance when testing, especially with the raw power toggle.
Test one press at a time and compare the physical remote and the ESP from
the same position with a separate BLE scanner. Existing YAML shadow-state
controls remain optimistic, not confirmed fireplace state.

The former 250 ms per-button duration and default interval are unchanged.
A longer test press may be interpreted as a held button. Start with the
existing duration and only adjust it if needed.
