# EPNL — Embedded PROFINET Library

[中文说明](README.zh-CN.md)

A portable **C99 PROFINET IO Controller** library for embedded systems.
The protocol behavior was reconstructed from real PROFINET traffic;
development included offline simulation validation.

This distribution contains only the PROFINET IO Controller protocol core
(packet encoding/decoding, connection/AR state machines, cyclic IO mechanisms)
and an example static configuration. It does not include test sources, host
tools, GUI applications, packet captures, vendor GSDML files or real hardware
drivers.

**Status:** development included offline simulation validation. Real-device /
isolated-lab validation has not been executed for this distribution. This is
not a certified PROFINET implementation.

**License:** CC0 1.0 Universal (SPDX: `CC0-1.0`, see `LICENSE`). The work is
dedicated to the public domain; no attribution or acceptance is required.
CC0 is not an OSI-approved license and does not grant patent or trademark
rights.

## A note from the author

This is not a legal requirement; it is engineering ethics. I do not want
anyone to integrate this project into a production line without having seen
this statement.

This project is intended for development, testing, debugging, diagnostics and
education. It is provided for learning and experimentation only; direct use in
real engineering or production environments is not recommended. Doing so
without thorough validation may lead to unexpected consequences. Whether and
how to use it, how to validate it, and who bears the resulting responsibility
are decisions for the user.

This note is not a license term and does not add conditions to CC0. It is a
personal request and engineering advice from the author.

## Features

- DCP Identify All / by name / by MAC, Set Name, Set IP, Flash LED.
- DCE/RPC connection management: Connect, Write, Read, Control, Release,
  Ping/Working keep-alive.
- AR lifecycle: parameterization, ParameterEnd, ApplicationReady,
  ModuleDiff recording, abort handling and bounded retries.
- RT_CLASS_1 cyclic IO: 2 ms configuration, CycleCounter, DataStatus,
  IOPS/IOCS and watchdog.
- Submodule-level I/Q access with separate input/output IOPS/IOCS.
- Alarms, LLDP neighbor table, SNMP v1/v2c GET/GetNext, I&M raw records.
- No dynamic allocation: no `malloc`, no OS calls in the protocol core.

## Design constraints

- ISO C99, `-Wall -Wextra -Werror -pedantic` clean.
- The protocol core does not include `<stdio.h>`, `<stdlib.h>`, `<time.h>` or
  OS headers.
- All persistent buffers are statically sized; capacity constants are in
  `include/epnl/pn_config.h`. No dynamic allocation.
- Single-threaded polling model. Network, time and logging are supplied by the
  integrator through `pn_port_t` (see `docs/porting.md`).
- No XML parsing at run time. Device configuration is compiled in as static
  tables.

## Repository layout

| Path | Contents |
|---|---|
| `include/epnl/` | Public headers; umbrella header `epnl/epnl.h` |
| `src/core/` | Protocol core (C99, no OS, no dynamic allocation) |
| `src/config/generated/` | Example static device configuration |
| `docs/api.md` | Public API |
| `docs/porting.md` | `pn_port` interface and integration checklist |
| `Makefile` | Builds `build/libepnl.a` |
| `LICENSE` | CC0 1.0 Universal |

## Build

```sh
make
```

On Windows with MinGW-w64:

```powershell
mingw32-make
```

The output is `build/libepnl.a`. Consumers compile with:

```text
-Iinclude -Isrc/config/generated
```

The second include path is required because the public master header includes
the generated configuration header.

## Integration sketch

```c
#include "epnl/epnl.h"

static pn_master_t g_master;
static const pn_master_config_t g_config = {
    &g_pn_cfg_controller,
    g_pn_cfg_devices,
    PN_CFG_DEVICE_COUNT,
    0,  /* event callback */
    0   /* user pointer */
};

void app_init(const pn_port_t *port)
{
    if (pn_master_init(&g_master, &g_config, port) == PN_OK) {
        (void)pn_master_start(&g_master);
    }
}

void app_poll(void)
{
    pn_master_poll(&g_master);
}
```

`pn_master_poll` advances all state machines and drains the receive queues of
the port layer. Call it at 1 ms or faster for a 2 ms IO cycle.

## Example configuration

`src/config/generated/` contains example device tables. All station names,
MAC addresses, IP addresses and ARUUIDs are **example values** and do not
correspond to any real installation. The I/O layouts demonstrate the
configuration format; replace the tables with your own device data before
connecting to real hardware. Vendor/device IDs and module identifiers describe
the example device profiles; they are not a compatibility claim. The
parameterization templates in `pn_cm_templates.c` are example records; verify
or replace them for your target devices.

## Scope and limitations

Implemented: DCP, RPC/CM, AR, RT_CLASS_1, submodule I/Q, alarms, LLDP,
SNMP v1/v2c GET/GetNext, I&M raw records.

Not implemented: IRT/PTCP, MRP, Shared Device, multiple controllers, DHCP,
TCP, SNMP v3/SET, runtime XML parsing, machine-control logic, real hardware
drivers, PROFINET certification.

Known gaps include alarm acknowledgement over the network, full I&M IM0 field
decoding, and validation against real devices. Use is recommended only on
equipment you are authorized to control.

## Intended use and disclaimers

- This project is intended for development, testing, debugging, diagnostics
  and education. It is provided for learning and experimentation only; direct
  use in real engineering or production environments is not recommended. EPNL
  implements general PROFINET procedures but makes no compatibility or
  interoperability commitment for any particular vendor's devices.
- Vendor and device names in the example configuration are used only to
  describe the configuration format. This project is not affiliated with,
  authorized, certified or endorsed by Siemens AG or any other vendor; names
  and trademarks belong to their respective owners.
- Use is recommended only on an isolated lab network or on devices you own or
  are explicitly authorized to operate. Use on unauthorized production
  networks, safety-related systems or critical infrastructure is strongly
  discouraged.
- The library does not guarantee compatibility with any device, nor the
  correctness of DCP writes, parameterization, cyclic IO, alarm handling or
  any other operation. Users are responsible for confirming device
  authorization, network isolation and compliance with applicable laws and
  standards, and assume all risk.
- The library is provided "as is", without any express or implied warranty;
  see `LICENSE` (CC0 1.0, Section 4) for the warranty disclaimer. To the
  extent permitted by applicable law, the project author disclaims liability
  for any loss or damage arising from use of the library.
- CC0 does not include any patent license. Commercial deployment of PROFINET
  implementations may require patent licenses from third parties, including
  Siemens AG. Users are responsible for obtaining any such licenses.

These notices are advisory and do not add conditions to the CC0 dedication;
CC0 itself includes a warranty disclaimer but no express limitation of
liability.

## License

EPNL is dedicated to the public domain under **CC0 1.0 Universal**
(SPDX: `CC0-1.0`, see `LICENSE`). You may copy, modify, distribute and use the
library for any purpose, including commercial purposes, without attribution.

CC0 waives copyright and related rights to the extent permitted by law; it
does not grant patent or trademark rights and provides no warranty. In
jurisdictions where moral rights cannot be waived, CC0's fallback public
license may apply. CC0 is not an OSI-approved license. Third-party trademarks
and specifications remain the property of their owners.

## Documentation

- `docs/api.md` — public API
- `docs/porting.md` — port interface and integration checklist

## Provenance and trademarks

The protocol implementation was written from standards and observed device
behavior. This distribution does not include any third-party reference
implementation source files. Vendor and device names in the example
configuration are trademarks of their respective owners and appear only to
describe the example layouts.
