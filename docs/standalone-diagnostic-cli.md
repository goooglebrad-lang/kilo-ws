# Standalone Diagnostic CLI Contract (S06)

The standalone PC (`pc.md` AUTO) is operated from a host tool that acts as the
**sole bus master while connected**. It uses the same packed codec
(`shared/comm/codec.h`) and link frames (`shared/comm/link.h`) as the
controllers, over a real serial adapter (S19) or the virtual transport
(`shared/comm/transport.h`) for validation. No Simulator API is required
(COM-T-005, COM-T-006).

## Transport (COM-T-004)

- Adapter interface: the HAL byte-link seam (`hal/include/byte_link.h`,
  `irr_byte_link_t`) over a UART/RS-485 driver (`hal/include/uart_driver.h`), or
  the virtual bus (`shared/comm/transport.h`) for validation. The master-side
  transaction service is `shared/comm/bus_service.h`.
- The host observes bus-idle discipline: it must not key up while the bus is
  busy, otherwise the frame collides and is discarded.

## Command set (PC-F-002)

`shared/comm/cli.h` enumerates the S06 contract; full semantics follow at S13
(scheduling) and S19 (host update):

| Command | Purpose |
| --- | --- |
| `STATUS` | read current state, active lease and mode |
| `PROGRAM` | program load / readback / enable |
| `TIME` | get/set wall clock |
| `CONFIG` | get/set controller configuration |
| `LOGS` | retrieve logs and modes |
| `MODE` | read/set operating mode |

Each command is one link frame (request) with a bounded number of retries and
a session-scoped sequence; the response is idempotent with respect to
duplicate requests.

## Wire budget (documented, 115200 8N1) (COM-T-011)

Computed by `shared/comm/wire_budget.h` for 32 VC:

- byte time ~86 us; worst-case link frame (41 B) ~3.5 ms.
- Full discovery scan and full poll are both bounded; the recommended lease
  bound exceeds the sum of discovery + full poll + active-operation window.
