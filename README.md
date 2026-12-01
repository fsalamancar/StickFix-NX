<p align="center">
  <img src="assets/banner.png" alt="StickFix NX: measure and fix Joy-Con stick drift, right on your Switch" width="100%">
</p>

<p align="center">
  <img alt="Platform" src="https://img.shields.io/badge/platform-Nintendo%20Switch-E60012">
  <img alt="Type" src="https://img.shields.io/badge/homebrew-NRO-2EE6D6">
  <img alt="libnx" src="https://img.shields.io/badge/built%20with-libnx-5A67A8">
  <img alt="License" src="https://img.shields.io/badge/license-MIT-3BF59B">
</p>

<p align="center">
  <b>Your Joy-Con drifts? Hide it in about a minute, from the console itself.</b><br>
  No PC, no screwdriver, and every change can be undone with one button.
</p>

---

**StickFix NX** is a homebrew app for the Nintendo Switch. It **measures** how far your analog stick drifts when you let go of it, then **raises the dead zone stored inside the controller** just enough to hide that drift. Before it changes anything it backs up the controller's factory data to the SD card, and after every write it reads the value back to confirm it.

## Real result

A right Joy-Con that kept pulling down (firmware 23.5.0, Atmosphère 1.12.2):

|                                             | Before            | After StickFix   |
|---------------------------------------------|-------------------|------------------|
| Dead zone stored in the controller          | 174 (12.5 % of travel) | 301 (21.6 %) |
| Largest movement with the stick released    | 2.7 % to 7.0 %    | **0.0 %**        |
| Released samples that were off-center       | 585 of 585        | **0 of 585**     |

## Features

- **Live stick view.** See where the stick sits when nobody touches it.
- **Guided 20-second drift test.** You let go, spin, let go, flick, let go. It records the worst position the stick reaches while released.
- **Smallest dead zone that hides it.** It recommends a value and lets you fine-tune it with the D-pad.
- **Full backup first.** It saves a raw dump of the controller's 4 KB factory sector (SPI `0x6000-0x6FFF`) once, and never overwrites it.
- **Writes only the dead-zone bits.** Calibration, colors, serial and everything else stay as they were.
- **Read-back verification.** If anything doesn't match, writing locks until you restore.
- **One-button restore** to the original value.
- **D-pad only menus.** The drifting stick is never used to navigate.

## Why this works

Joy-Con drift is almost always wear. The stick measures its position with small potentiometers, and as they wear the reading at rest stops landing exactly on center. It wanders a few percent instead, and games read that as a push.

The Switch ignores any movement smaller than the stick's **dead zone**, a value every controller stores in its own flash memory. The system's *Calibrate Control Sticks* only re-centers the stick and never changes the dead zone. StickFix raises the dead zone to just past the drift you measured.

> **Trade-off:** a bigger dead zone means the stick has to move a little further before games react. If the recommendation goes above about 30 % of stick travel, the app tells you so. At that point the real fix is replacing the stick module.

## How it works

```mermaid
flowchart LR
    A[Pick controller] --> B[Read identity,<br>calibration and<br>stick parameters]
    B --> C{Official Joy-Con<br>or Pro Controller?}
    C -- no --> M[Measure only]
    C -- yes --> D[Back up SPI<br>0x6000-0x6FFF<br>to the SD card]
    D --> E[Guided<br>drift test]
    E --> F[Recommend<br>dead zone]
    F --> G[Write dead-zone<br>bits only]
    G --> H[Read back<br>and compare]
    H --> I[Reconnect the<br>controller]
    I --> E
```

### What it reads and writes

| SPI address        | Size     | Content                                                        | StickFix |
|--------------------|----------|----------------------------------------------------------------|----------|
| `0x6000`           | `0x50`   | serial number, device type, factory IMU and stick calibration  | read only (identifies the controller) |
| `0x8010`           | `0x16`   | user stick calibration (magic `B2 A1`)                         | read only |
| `0x6086`, `0x6098` | 18 + 18  | stick parameters: dead zone (12 bits), range ratio (12 bits) and more | **only the 12 dead-zone bits** |

The dead zone is packed with the range ratio: `dz = ((b[4] << 8) & 0xF00) | b[3]`. The high nibble of `b[4]` belongs to the range ratio, and StickFix leaves it untouched.

### Safety checks

1. **Supported controllers only.** It writes only when the system type and the controller's own device-type byte agree on Joy-Con (L), Joy-Con (R) or Pro Controller.
2. **Double reads.** It reads identity and stick parameters twice, and any difference aborts.
3. **Write-once backup.** The backup is named after a hash of the controller's factory data, written to a temp file and then renamed, and never overwritten.
4. **Checks before writing.**
   - The identity must still match.
   - Every bit outside the dead zone must equal the backup.
   - What gets written is the backup's bytes with only the dead zone replaced.
5. **Bounded values.** The dead zone stays between `0x20` and 40 % of stick travel.
6. **Checks after writing.** It reads back both blocks and the identity. Any mismatch locks writing until you restore.
7. **Small transfers.** Each SPI transfer is at most `0x1D` bytes, the controller's own limit.

## Install

1. Download `stickfix.nro` from [Releases](../../releases/latest).
2. Copy it to your SD card as `sdmc:/switch/stickfix/stickfix.nro`.
3. Open it from the Homebrew Menu. You need custom firmware (Atmosphère).

## Usage

1. Choose the controller with the **D-pad** and press **A**. The first time, it saves the backup, which takes a few seconds.
2. Press **A** to measure and follow the prompts on screen (about 20 seconds).
3. Read the recommendation, adjust it if you like, then press **X** and **A** to write it.
4. Slide the Joy-Con off and back on, or press **−** for a wireless controller. Then reopen it in StickFix and **measure again**.
5. If it says *"No drift outside the current dead zone"*, the drift is hidden.

| Button          | Action                                   |
|-----------------|------------------------------------------|
| D-pad Up/Down   | choose controller                        |
| A               | open / start the drift test / confirm    |
| D-pad Left/Right| dead zone −5 / +5                         |
| L / R (SL / SR) | dead zone −25 / +25                       |
| X               | write the new dead zone                  |
| Y               | restore the original                     |
| −               | disconnect the controller                |
| B               | back                                     |
| +               | exit                                     |

```text
StickFix NX 1.0.0 - measure and fix stick drift
Joy-Con (R)  - attached to console   serial: XCW...
--------------------------------------------------------------------------------
Right stick: factory calibration, center 2046/2079, min travel 1391
Dead zone stored in controller: 174 / 174  (12.5% of travel)   original: 174

     Right stick
     .....................
     ..........+..........        @ = where the stick is right now
     ..........@..........        + = center
     .....................
     X   +0.0%  Y   -3.1%

>> LET GO! Hands off...
[##########################..............]   (B = cancel)
```
*(illustration of the text screen)*

## Undo

Open the controller in StickFix and press **Y**. Everything StickFix creates lives in `sdmc:/config/stickfix/`:

| File                              | What it is |
|-----------------------------------|------------|
| `JCL_<hash>_spi6000.bin`, `JCR_…`, `PRO_…` | raw 4 KB dump of SPI `0x6000-0x6FFF`, taken before the first write |
| `log.txt`                         | every read, measurement, write and verification, with timestamps |

## Limitations

- **Official controllers only.** Third-party or emulated controllers (through sys-con or MissionControl) can be measured but are never written to.
- **Pro Controller: one value for both sticks.** The two parameter blocks are not documented as left and right, so StickFix writes the same dead zone to both.
- **Drift is hidden, not repaired.** Worn sticks can get worse over time; measure again now and then.
- **Testing so far:** a Joy-Con (R) on firmware 23.5.0 with Atmosphère 1.12.2. Writing to a Joy-Con (L) or a Pro Controller has not been tested on hardware yet. Reports are welcome.

## Building from source

You need [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the `switch-dev` package (libnx).

```sh
export DEVKITPRO=/opt/devkitpro
make                      # -> stickfix.nro
```

Host tests for the packing and dead-zone math:

```sh
cc -std=c11 -Wall -Wextra -Isource tests/test_calib.c source/calib.c -o test_calib && ./test_calib
```

Logo, banner and icon are generated with `python3 assets/build_assets.py` (needs Google Chrome and ImageMagick).

| Path               | Purpose |
|--------------------|---------|
| `source/calib.c`   | pure packing / decoding / dead-zone math (host-testable) |
| `source/pads.c`    | controller list, supported-type check, SPI reads |
| `source/safety.c`  | backup, write, restore: the only code that writes to the controller |
| `source/measure.c` | the guided drift test |
| `source/main.c`    | screens and input |

## Credits

- [dekuNukem/Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering) for the SPI flash layout.
- [CTCaer/jc_toolkit](https://github.com/CTCaer/jc_toolkit) for the stick parameter packing.
- [switchbrew/libnx](https://github.com/switchbrew/libnx) for the HID debug and system services.

## Disclaimer

StickFix NX is not affiliated with or endorsed by Nintendo. *Nintendo Switch* and *Joy-Con* are trademarks of Nintendo. The app writes to your controller's flash memory. It backs up first and verifies every write, but you use it at your own risk.

## License

[MIT](LICENSE)
