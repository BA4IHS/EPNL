# Changelog

All notable changes to EPNL are documented here.

## [0.1.0] - 2026-12-12

### Added

- Portable C99 PROFINET IO Controller core: DCP, DCE/RPC connection
  management, AR lifecycle, RT_CLASS_1 cyclic IO, submodule-level I/Q,
  alarms, LLDP, SNMP v1/v2c GET/GetNext and I&M raw records.
- Public headers under `include/epnl/` with umbrella header `epnl/epnl.h`.
- Example static device configuration under `src/config/generated/`.
- `docs/api.md`, `docs/porting.md` and a library-only `Makefile`.
- `LICENSE`: CC0 1.0 Universal public domain dedication
  (SPDX: `CC0-1.0`).
- Intended-use and disclaimer notices in both READMEs. They are advisory only
  and do not add conditions to the CC0 dedication.
- Patent-license responsibility notice: CC0 grants no patent license; users
  must obtain any required third-party patent licenses.
- Author's note: the project is intended for development, testing, debugging,
  diagnostics and education. It is provided for learning and experimentation
  only; direct use in real engineering or production environments is not
  recommended. The note is advisory and is not a license term.

### Changed

- Repository reduced to the embedded library, its documentation and build
  file. Host tools, GUI applications, adapters, simulation, tests and capture
  analysis are not part of this distribution.
- Example configuration anonymized: station names, MAC addresses, IP
  addresses and ARUUIDs no longer correspond to a real installation.
- LLDP system/port descriptions generalized; the management address is now
  taken from the controller configuration instead of a fixed address.

### Removed

- Test cases, simulator, host tools, Windows probes/GUI, capture analysis,
  packet captures, vendor GSDML inputs and build artifacts.
- Historical project records and delivered acceptance reports.

### Known limitations

- Development included offline simulation validation; test sources are not
  included. No real-device or isolated-lab validation in this distribution.
- Not a certified PROFINET implementation.
- Alarm acknowledgement over the network and full I&M IM0 decoding are not
  implemented.
- Released under CC0 1.0, which is not OSI-approved and does not grant
  patent or trademark rights. No acceptance condition is attached.
