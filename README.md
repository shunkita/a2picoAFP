# a2picoAFP: Apple II AppleShare / AFP Network Filing Firmware

`a2picoAFP` is an Apple II expansion card firmware for the A2Pico2 series (RP2350). It natively mounts AFP volumes on ProDOS 8 over Wi-Fi (CYW43) or W5500 Ethernet using both **AFP over TCP (DSI, port 548)** and **AFP over AppleTalk (ASP over EtherTalk)**.

## Firmware Variants & Supported Hardware

| Transport | A2Pico2Lite W | A2Pico2 WE | Variant Binary |
|---|---|---|---|
| Wi-Fi (CYW43) | Yes | Yes | `a2picoAFP-Wifi.uf2` |
| Ethernet (W5500) | - | Yes | `a2picoAFP-Ether.uf2` |

- **Host CPU Requirement**: **65C02 is required** (Apple //e Enhanced, Apple IIc, Apple IIGS, etc.). Unenhanced NMOS 6502 (Apple II, Apple II+, unenhanced Apple //e) is not supported.

## Supported Protocols, AFP Versions & UAMs

- **Transports**:
  - **AFP over TCP (DSI, port 548)**: Supports mDNS discovery (`_afpovertcp._tcp.local`) and manual IPv4 entry.
  - **AFP over AppleTalk (ASP over EtherTalk / ELAP)**: Built-in AARP, DDP, ATP, NBP (`AFPServer` lookup and `Workstation` responder), and ASP protocol stack. Operates on a single local L2 segment (default `*` zone); **ZIP and RTMP are not supported**.
- **Supported AFP Versions**:
  - **AFP over TCP (DSI)**: `AFPVersion 2.1` and `AFP2.2`
  - **AFP over AppleTalk (ASP)**: `AFPVersion 2.0`, `AFPVersion 2.1`, and `AFP2.2`
- **Supported UAMs (DSI & ASP)**:
  - `No User Authent` (Guest — requires Guest access enabled on the server)
  - `Cleartxt Passwrd` (Registered User: username up to 31 chars, password up to 8 chars)

## Tested Environment

- **Host Machine**: Apple //e Enhanced (65C02)
- **OS & Utilities**: ProDOS 8 (`BASIC.SYSTEM`, Apple II System Utilities 3.1)
- **AFP / AppleShare Servers**:
  - Netatalk 2.2.4 (AFP over TCP port 548 and AppleTalk/ASP)
  - Macintosh SE/30 (System 7.5.5J + AppleShare Server 3.0, AppleTalk/ASP)

## Differences from the Apple II Workstation Card

1. **Physical Network Interface**: Uses Wi-Fi (CYW43) or W5500 Ethernet (AFP over TCP/DSI and EtherTalk/ASP) rather than physical LocalTalk (SCC 8530).
2. **Self-Contained Diskless Boot (No `a2boot` Server Required)**: Unlike the Workstation Card, which downloads Apple II Boot Blocks over the network from an `a2boot` server, `a2picoAFP` embeds its boot loader and interactive setup UI (40-column Wi-Fi setup + 80-column MouseText AppleShare Log On UI) directly in the card firmware. An `ATINIT` file on the server is optional; in the default `AUTO` mode, it launches the first `.SYSTEM` file in the root of the boot volume.
3. **Host Bus-Slave Architecture & Volume / Prefix Management**: Unlike the Apple II Workstation Card, which can inspect host RAM (`$BF31`/`$BF32` `DEVLST`, etc.) via onboard DMA, the RP2350 operates as an Apple II bus slave and cannot directly read host memory. In addition, bypassing to the original ProDOS kernel (`SlotExitBypass`) is a one-way transition, so `a2picoAFP` cannot observe whether a bypassed `SET_PREFIX ($C6)` succeeded or failed on the ProDOS side. To keep active AFP prefix state and `$BF30` (`DEVNUM`) consistent, `a2picoAFP` caches local `ON_LINE` volumes at boot; when switching to removable media inserted after boot, run `PREFIX /` first to clear the active prefix.
4. **Dot-File & Invisible Entry Filtering**: Unlike the Workstation Card ROM `FPEnumerate`, `a2picoAFP` hides dot-prefixed entries (`.AppleDouble`, `.DS_Store`, etc.) and entries marked Invisible in AFP Attributes or `FinderInfo` from `CAT` directory listings.

## Unsupported Protocols, Features & MLI Calls

- **AppleTalk Routing / Zone / Printing Protocols**:
  - **ZIP** (Zone Information Protocol) and **RTMP** (Routing Table Maintenance Protocol) are not supported; cross-router zone selection (e.g., GlobalTalk zones) is unavailable.
  - **PAP** (Printer Access Protocol) and **RPM** (Remote Print Manager) are not supported.
- **AFP 3.x & Encrypted UAMs**:
  - AFP 3.x extensions (UTF-8 long filenames, 64-bit file offsets) are not supported.
  - Encrypted authentication methods (`Randnum exchange`, `2-Way Randnum exchange`, `DHCAST128`, `DHX2`) are not supported.
- **Non-Empty Resource Forks**:
  - Modifying, deleting, renaming, or changing metadata on Macintosh files with a non-empty resource fork via standard ProDOS MLI calls is blocked to prevent data loss.
- **Unsupported / Bypassed ProDOS 8 MLI Calls**:
  - **Block I/O (`READ_BLOCK $80`, `WRITE_BLOCK $81`)**: Not supported for AFP volumes (bypassed to local ProDOS devices); block-level disk utilities cannot operate on AFP volumes.
  - **Kernel & Buffer Management (`QUIT $65`, `ALLOC_INTERRUPT $40`, `DEALLOC_INTERRUPT $41`, `GET_TIME $82`, `SET_BUF $D2`, `GET_BUF $D3`)**: Passed through to the native ProDOS 8 kernel (for `QUIT $65`, any remaining open AFP files are closed first; for `GET_TIME $82`, AFP server time is populated only when no hardware RTC is present).
  - **PFI (`$42`)**: Dynamic session/mount control subcommands (`FILogin`, `FIMountVol`, `FILogOut`) and GS/OS `FIHooks ($37)` are not supported.
- **Slot Placement with `a2retroNET`**:
  - When coexisting with `a2retroNET`, install `a2retroNET` in a higher slot (e.g., Slot 7) and `a2picoAFP` in a lower slot (e.g., Slot 5). Placing `a2picoAFP` in a higher slot than `a2retroNET` can cause `PRODOS_INIT` slot scanning to hang on `Cmd+Reset` re-logon after the first boot.

## Configuration

### AFP Server Setup (Netatalk 2.x)

- Configure Netatalk 2.x (`afpd.conf`) to listen on AFP over TCP (`-tcp -port 548`) and/or AppleTalk (`-ddp`).
- Enable `uams_clrtxt.so` and/or `uams_guest.so` in `afpd.conf` for AFP 2.x logon.
- Define shared volumes in `AppleVolumes.default`.

### Apple II On-Screen Setup (CONFIG)

- **Wi-Fi variant (`a2picoAFP-Wifi.uf2`)**: Automatically opens the 40-column Wi-Fi setup screen on first boot. On subsequent boots, press `C` or `Esc` while connecting to reopen Wi-Fi setup, then proceed to the 80-column MouseText server selection, login, and volume selection screens.
- **Ethernet variant (`a2picoAFP-Ether.uf2`)**: Skips Wi-Fi setup and proceeds directly to the 80-column MouseText server selection, login, and volume selection screens once Ethernet link and DHCP are ready (press `C` or `Esc` to return to configuration as needed).

## Building the Firmware

```sh
cmake -S . -B build -DPICO_BOARD=a2pico2
cmake --build build -j
```

Output binaries under `build/`:

- `build/a2picoAFP-Wifi.uf2`
- `build/a2picoAFP-Ether.uf2`

## License

Licensed under the [MIT License](LICENSE).
