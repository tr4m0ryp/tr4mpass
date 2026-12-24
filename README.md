# tr4mpass

<p align="center">
  <a href="https://x.com/tr4m0ryp"><img alt="Follow on X" src="https://img.shields.io/badge/X-@tr4m0ryp-000000?logo=x&logoColor=white"></a>
</p>

Free, open-source iCloud Activation Lock bypass. Runs on your computer, no servers or payments. Plug in your device and run.

> **iOS 26.2 and later are not yet supported.** Support is being worked on. Current version works with iOS 12 through 26.1.

Works on iPhone 5s through iPhone 15 Pro Max, most iPads, and iPod touch. [Full device list below.](#supported-devices)

## Get Started

```bash
git clone https://github.com/tr4m0ryp/tr4mpass.git
cd tr4mpass
./start.sh
```

The tool handles everything from there: installing dependencies, building, detecting your device, guiding you through each step, and running the bypass. Works on macOS, Linux, and Windows (via WSL).

<details>
<summary>DFU mode instructions (the tool will also show these)</summary>

**Home button devices (iPhone 7 and older):**
1. Connect via USB, power off completely
2. Hold Power + Home for 10 seconds
3. Release Power, keep holding Home for 5 more seconds
4. Screen must be completely black (no Apple logo)

**Face ID / no Home button (iPhone 8 and newer):**
1. Connect via USB
2. Quick-press Volume Up, then Volume Down
3. Hold Side button until screen goes black
4. Hold Side + Volume Down for 5 seconds
5. Release Side, keep holding Volume Down for 10 seconds
6. Screen must be completely black

</details>

## Need Help?

The tool shows clear error messages when something goes wrong, with steps to fix it. If you're still stuck, [open an issue](https://github.com/tr4m0ryp/tr4mpass/issues).

## Disclaimer

This tool is for authorized security research only, developed under the [Apple Security Bounty](https://security.apple.com/bounty/) program. Only use on devices you own or have written authorization to test. No warranty.

---

## Technical Details

tr4mpass selects one of three bypass paths automatically based on your device's chip. No configuration needed.

- **Path A:** checkm8 (A5-A11, any iOS)
- **Path B:** Session activation (A12+, iOS 12-26.1)
- **Path C:** usbliter8-assisted (A12/A13, requires RP2350 hardware, any iOS)

### Path A: checkm8 (A5 through A11)

Exploits [CVE-2019-8900](https://theapplewiki.com/wiki/Checkm8_Exploit), a use-after-free in the BootROM's USB DFU stack. The BootROM is mask ROM burned into silicon at fabrication, so Apple cannot patch it with software updates. This makes the exploit permanent and effective on any iOS version the device can run.

The exploit triggers a controlled heap overflow during DFU USB descriptor handling, gains code execution in the BootROM context, loads a custom ramdisk, patches the kernel to allow unsigned code, injects an activation record, removes the Setup.app lock screen, and verifies activation state.

**Affected chips:** A5, A5 Rev B, A6, A6X, A7, A8, A8X, A9, A9X, A10, A10X, A11, T2, S1P, S2, S3

**iOS range:** any version the device supports (iOS 7 through iOS 16.x)

**Limitations:** tethered (lost on reboot). iPhone 5s and iPhone 6 lose cellular service after bypass (WiFi only). All others keep full signal.

```mermaid
flowchart TD
    classDef start fill:#2d6a4f,stroke:#1b4332,color:#fff
    classDef exploit fill:#1d3557,stroke:#0d1b2a,color:#fff
    classDef fs fill:#e76f51,stroke:#c1440e,color:#fff
    classDef done fill:#2d6a4f,stroke:#1b4332,color:#fff

    A[Device in DFU Mode]:::start
    B[Send checkm8 exploit<br/>heap overflow + use-after-free<br/>in SecureROM USB stack]:::exploit
    C[Execute shellcode<br/>in bootrom context]:::exploit
    D[Load custom ramdisk<br/>via USB]:::exploit
    E[Patch kernel<br/>bypass code signing]:::exploit
    F[Mount root filesystem<br/>read-write]:::fs
    G[Inject activation record<br/>remove Setup.app]:::fs
    H[Reboot device]:::fs
    I[Device activated<br/>tethered: lost on reboot]:::done

    A --> B --> C --> D --> E --> F --> G --> H --> I
```

### Path B: Session Activation (A12 and later)

This is the novel path. It does not exploit a hardware vulnerability. Instead, it uses Apple's own offline activation protocol (drmHandshake session mode) to change the device's lock state. The approach works because mobileactivationd's offline activation path accepts locally-crafted session responses, including activation records where certain Secure Enclave-sealed fields are left empty.

#### The 10-Step Flow

**Step 1: DFU to Recovery.** The device starts in DFU mode. tr4mpass sends a DFU_ABORT USB control transfer, which causes the device to reboot into Recovery mode (USB PID changes from 0x1227 to 0x1281). The tool polls USB until the new PID appears.

**Step 2: Identity Manipulation.** In Recovery mode, the tool reads the device serial via `irecv_get_device_info()`, appends a ` PWND:[checkm8]` marker to the serial string, and writes it back with `irecv_setenv("serial-number", ...)`. It then reads the serial again to verify the marker persists. This tagged serial tells the activation subsystem that the device is in a known-exploited state. A multi-index probe fallback handles devices that report the serial at non-standard USB descriptor indices.

**Step 3: Recovery to Normal iOS.** The tool sends `irecv_reboot()`, which boots the device into normal iOS. It polls `idevice_get_device_list()` until the device appears as a lockdownd client, then establishes a lockdown connection for the remaining steps.

**Step 4: Signal Detection.** The tool queries the device's IMEI and MEID fields via lockdownd. If either is present and non-empty, the device has a cellular radio (signal preserved after bypass). If both are absent, the device is WiFi-only.

**Step 5: Session Info Request.** A `CreateTunnel1SessionInfoRequest` is sent through the libimobiledevice mobileactivation API. This returns the session parameters the device expects for the DRM handshake, including the HandshakeRequestMessage.

**Step 6: DRM Handshake.** The tool builds an offline handshake response. It echoes back the HandshakeRequestMessage from Step 5 and provides empty blobs for `FDRBlob`, `SUInfo`, and `serverKP`. In the offline activation path, mobileactivationd does not validate these fields against Apple's servers, so empty values are accepted.

**Step 7: Activation Info Request.** A `CreateActivationInfoRequest` is sent with `BasebandWaitCount=90`, which gives the baseband firmware time to initialize before activation proceeds. The response contains the device's activation challenge, including its ECID, ChipID, and HardwareModel.

**Step 8: Record Building and Activation.** The tool constructs an A12+ activation record containing the AccountToken, signing certificates, ECID, HardwareModel, ChipID, and `SessionMode=true`. Three fields are set to empty blobs because they are sealed by the Secure Enclave Processor (SEP) and cannot be read or forged from outside:

- **FairPlayKeyData** -- DRM key material generated inside the SEP's FairPlay engine
- **RKCData** -- Remote Key Chain blob, encrypted by the SEP's key hierarchy
- **SepNonce** -- replay-protection nonce, generated fresh by the SEP per activation attempt

The offline activation path in mobileactivationd does not enforce these fields. The tool then calls `mobileactivation_activate_with_session()` to submit the record.

**Step 9: Deletescript Cleanup.** An iOS-version-aware cleanup runs to remove activation lock artifacts. The specific files and plists targeted vary by iOS major version. This removes the Setup.app lock screen and prevents the device from re-entering the activation flow on next unlock.

**Step 10: Verification.** The tool sends a `GetActivationStateRequest` to confirm the device now reports as activated.

**iOS range:** iOS 12 through 26.1

**Why iOS 26.2 broke this:** Apple shipped two changes in iOS 26.2 that together block the offline activation path:

1. All five factory activation commands were removed from mobileactivationd. The offline session activation protocol no longer exists in the daemon.
2. Activation nonce enforcement was added. The FairPlay DRM engine now checks the device's lock status locally before generating a nonce. This check runs before certificate chain validation, so even a valid FDR-LOCAL signed record fails because the nonce is never issued.

**Limitations:** tethered (lost on reboot). Cellular service is preserved on all A12+ devices.

```mermaid
flowchart TD
    classDef start fill:#2d6a4f,stroke:#1b4332,color:#fff
    classDef usb fill:#1d3557,stroke:#0d1b2a,color:#fff
    classDef session fill:#6a1b9a,stroke:#4a148c,color:#fff
    classDef finalize fill:#e76f51,stroke:#c1440e,color:#fff
    classDef done fill:#2d6a4f,stroke:#1b4332,color:#fff
    classDef note fill:#fff3cd,stroke:#856404,color:#333

    subgraph USB["USB Phase"]
        A[Device in DFU Mode]:::start
        B[Reboot to Recovery<br/>USB control transfer,<br/>poll PID 0x1281]:::usb
        C[Read device serial via USB<br/>append PWND:checkm8 marker]:::usb
        D[Reboot to Normal iOS<br/>poll lockdownd]:::usb
    end

    subgraph SESSION["Session Phase"]
        E[Detect cellular vs WiFi<br/>from IMEI/MEID presence]:::session
        F[Request session info<br/>CreateTunnel1SessionInfoRequest]:::session
        G[DRM handshake<br/>echo HandshakeRequestMessage,<br/>empty FDRBlob/SUInfo/serverKP]:::session
        H[Request activation info<br/>BasebandWaitCount=90]:::session
        I[Build activation record<br/>AccountToken, certs, ECID, ChipID<br/>SessionMode=true]:::session
    end

    subgraph FINAL["Finalize"]
        J[Activate device<br/>mobileactivation session call]:::finalize
        K[Deletescript cleanup<br/>iOS-version-aware]:::finalize
        L[Verify activation state]:::finalize
        M[Device activated]:::done
    end

    A --> B --> C --> D --> E
    E --> F --> G --> H --> I
    I --> J --> K --> L --> M

    N["SEP-sealed fields (FairPlayKeyData,<br/>RKCData, SepNonce) left empty.<br/>Patched mobileactivationd accepts<br/>them in offline session mode."]:::note
    O["iOS 26.2+ BLOCKED: Apple removed<br/>factory activation commands and<br/>added nonce enforcement."]:::note

    I -.- N
    M -.- O
```

### Path C: usbliter8-Assisted (A12/A13)

Hardware-assisted bypass using the [usbliter8](https://github.com/paradigmshift-dev/usbliter8) unpatchable SecureROM exploit by Paradigm Shift. Requires an RP2350 microcontroller connected to the device in DFU mode. The exploit targets a separate bootROM vulnerability in A12/A13 silicon, granting code execution at the SecureROM level on chips that checkm8 cannot reach.

tr4mpass v2.2+ can consume a usbliter8-exploited device for activation bypass: once the RP2350 has gained execution, tr4mpass takes over for payload delivery, activation record injection, and cleanup. This path works on any iOS version the device supports, since the vulnerability is in mask ROM.

**Chips:** A12, A13

**iOS range:** any version the device supports

**Requirements:** RP2350 microcontroller, USB-C cable, device in DFU mode

**Limitations:** tethered (lost on reboot). Requires external hardware. Cellular service preserved.

#### Online Activation (alternative)

tr4mpass also includes a complete online activation path via the `--activate-only` subcommand. This POSTs to `albert.apple.com` for a real server-signed activation record. It is a separate flow from the offline session method and is documented for completeness.

### Architecture

```mermaid
flowchart TD
    classDef entry fill:#2d6a4f,stroke:#1b4332,color:#fff
    classDef core fill:#1d3557,stroke:#0d1b2a,color:#fff
    classDef pathA fill:#e76f51,stroke:#c1440e,color:#fff
    classDef pathB fill:#6a1b9a,stroke:#4a148c,color:#fff
    classDef pathC fill:#b45309,stroke:#78350f,color:#fff
    classDef lib fill:#495057,stroke:#212529,color:#fff

    subgraph ENTRY["Entry Point"]
        S["start.sh<br/>OS detect, deps install,<br/>DFU guide, device detection"]:::entry
    end

    subgraph CORE["Core"]
        M["main.c<br/>CLI parsing, orchestration,<br/>path selection (A5-A11 → A, A12+ → B, A12/A13+RP2350 → C)"]:::core
    end

    subgraph PATHA["Path A — checkm8 (A5-A11)"]
        PA1[DFU protocol handler]:::pathA
        PA2[Exploit stages<br/>heap overflow, use-after-free]:::pathA
        PA3[Payload assembly<br/>shellcode, ramdisk, patches]:::pathA
    end

    subgraph PATHB["Path B — Session Activation (A12+)"]
        PB1[Identity manipulation<br/>serial read, PWND marker]:::pathB
        PB2[Session protocol<br/>tunnel, handshake, activation info]:::pathB
        PB3[Record builder<br/>certs, tokens, session mode]:::pathB
    end

    subgraph PATHC["Path C — usbliter8 (A12/A13)"]
        PC1[RP2350 handoff<br/>detect exploited device]:::pathC
        PC2[Payload delivery<br/>via USB from host]:::pathC
        PC3[Activation + cleanup<br/>reuse Path B finalize]:::pathC
    end

    subgraph LIBS["Shared Libraries"]
        L1[libusb]:::lib
        L2[libimobiledevice]:::lib
        L3[libplist]:::lib
        L4[OpenSSL]:::lib
        L5[libcurl]:::lib
    end

    S --> M
    M --> PA1 & PB1 & PC1
    PA1 --> PA2 --> PA3
    PB1 --> PB2 --> PB3
    PC1 --> PC2 --> PC3
    PA3 --> L1 & L4
    PB3 --> L1 & L2 & L3 & L4 & L5
    PC3 --> L1 & L2 & L3 & L4
```

```
start.sh                    Guided wrapper (OS detection, dependency install, DFU guide)
  main.c                    CLI, device detection, automatic path selection
    Path A    Path B    Path C    Bypass strategies (selected by CPID + hardware)
    checkm8   identity  usbliter8 Exploit / identity manipulation
    jailbreak session   handoff   Activation protocol
  DFU protocol              Low-level USB DFU transfers
  activation record         Record builder, session client, online client
  deletescript              iOS-version-aware cleanup
  libusb  libimobiledevice  libplist  OpenSSL  libcurl  libssh2
```

### Source Layout

C99, 21 source files, 20 headers. Every file under 300 lines. The Makefile auto-discovers sources.

| Module | Purpose |
|--------|---------|
| `src/main.c` | Entry point, CLI, orchestration |
| `src/device/` | USB detection, lockdownd, chip database (A5 through A17 Pro) |
| `src/exploit/` | checkm8 exploit stages, DFU protocol, payload assembly |
| `src/bypass/` | Path A, Path B, signal detection, deletescript, AFC utilities |
| `src/activation/` | Activation client, session protocol, record builder, online client |
| `src/util/` | Logging, plist helpers, USB helpers, WSL compatibility |

---

## Supported Devices

### iPhone

| Device | Chip | Path | Signal After Bypass |
|--------|------|------|---------------------|
| iPhone 5s | A7 | A (checkm8) | WiFi only |
| iPhone 6 / 6 Plus | A8 | A (checkm8) | WiFi only |
| iPhone 6s / 6s Plus | A9 | A (checkm8) | Yes |
| iPhone SE (1st gen) | A9 | A (checkm8) | Yes |
| iPhone 7 / 7 Plus | A10 | A (checkm8) | Yes |
| iPhone 8 / 8 Plus | A11 | A (checkm8) | Yes |
| iPhone X | A11 | A (checkm8) | Yes |
| iPhone XR | A12 | B (session) / C (usbliter8) | Yes |
| iPhone XS / XS Max | A12 | B (session) / C (usbliter8) | Yes |
| iPhone 11 / Pro / Pro Max | A13 | B (session) / C (usbliter8) | Yes |
| iPhone SE (2nd gen) | A13 | B (session) / C (usbliter8) | Yes |
| iPhone 12 / Mini / Pro / Pro Max | A14 | B (session) | Yes |
| iPhone 13 / Mini / Pro / Pro Max | A15 | B (session) | Yes |
| iPhone SE (3rd gen) | A15 | B (session) | Yes |
| iPhone 14 / Plus | A15 | B (session) | Yes |
| iPhone 14 Pro / Pro Max | A16 | B (session) | Yes |
| iPhone 15 / Plus | A16 | B (session) | Yes |
| iPhone 15 Pro / Pro Max | A17 | B (session) | Yes |

### iPad

| Device | Chip | Path |
|--------|------|------|
| iPad Air | A7 | A (checkm8) |
| iPad Air 2 | A8X | A (checkm8) |
| iPad mini 4 | A8 | A (checkm8) |
| iPad Pro (1st gen) | A9X | A (checkm8) |
| iPad (5th-7th gen) | A9-A10 | A (checkm8) |
| iPad Pro (2nd gen) | A10X | A (checkm8) |
| iPad Pro (3rd/4th gen) | A12/A12Z | B (session) / C (usbliter8) |
| iPad Air (4th/5th gen) | A14/M1 | B (session) |
| iPad Pro (5th/6th gen) | M1/M2 | B (session) |

### Other

| Device | Chip | Path |
|--------|------|------|
| iPod touch (6th gen) | A8 | A (checkm8) |
| iPod touch (7th gen) | A10 | A (checkm8) |
| Apple TV 4K (1st gen) | A10X | A (checkm8) |
| Apple Watch Series 1-3 | S1P/S3 | A (checkm8) |

**Signal after bypass:** "Yes" means cellular service (calls, texts, data) keeps working. "WiFi only" means the device works on WiFi but cellular is disabled. This affects older A7/A8 devices and all WiFi-only iPads.

---

## Advanced Usage

```bash
make                        # Build manually
./tr4mpass --detect-only    # Identify device without bypassing
./tr4mpass --verbose        # Full debug output
./tr4mpass --force-path-a   # Force checkm8 path (A5-A11)
./tr4mpass --force-path-b   # Force session path (A12+)
./tr4mpass --activate-only  # Online activation via albert.apple.com
./tr4mpass --dry-run        # Preview without executing
```

<details>
<summary>Manual dependency install: macOS</summary>

```bash
brew install libimobiledevice libirecovery libusb libplist openssl pkg-config
```

</details>

<details>
<summary>Manual dependency install: Linux (Debian/Ubuntu/Kali)</summary>

```bash
sudo apt-get install -y \
    libimobiledevice-dev libusb-1.0-0-dev libplist-dev \
    libssl-dev libssh2-1-dev pkg-config build-essential usbutils usbmuxd

sudo apt-get install -y libirecovery-1.0-dev || sudo apt-get install -y libirecovery-dev
sudo apt-get install -y libcurl4-openssl-dev || sudo apt-get install -y libcurl4-gnutls-dev
```

</details>

<details>
<summary>Manual dependency install: Linux (Fedora)</summary>

```bash
sudo dnf install -y \
    libimobiledevice-devel libirecovery-devel libusb1-devel \
    libplist-devel openssl-devel pkg-config gcc make
```

</details>

<details>
<summary>Windows (WSL required)</summary>

Native Windows is not supported. Install WSL first:

```powershell
wsl --install
```

Restart your computer, open a WSL terminal, then follow the Linux instructions.

</details>

---

## iOS 26.3+ (Research in Progress)

Current bypass methods work up to iOS 26.1. iOS 26.2 removed the offline activation path that Path B depends on.

A potential bypass vector has been identified through **VU#346053**, an unpatched vulnerability in Apple's activation server that accepts unsigned XML payloads. This could enable bypass via a captive portal during device setup, without needing any exploit or jailbreak.

**Not implemented yet.** See [`26.3-vulnerability.md`](26.3-vulnerability.md) for the full technical analysis, proposed attack chain, and implementation roadmap.

**External research:**
- [murphieslaw23's 26.3 analysis](https://github.com/murphieslaw23/26.3-vulnerability.md) -- the most complete public research on iOS 26.3 activation internals. Confirms only 6 mobileactivationd commands remain. Documents the nonce barrier (FairPlay DRM checks lock status before generating nonce) and 4 forward paths: WebKit RCE via captive portal, HTTP activation endpoint discovery, TLS downgrade during captive portal transition, and firmware diffing of mobileactivationd between 26.1 and 26.3.
- [ncxcy/iOS-26.5-mobileactivationd-vulns](https://github.com/ncxcy/iOS-26.5-mobileactivationd-vulns) -- claims nonce comparison is never performed in iOS 26.5 activation record verification. Unverified, single author. If true, Path B might work on 26.5 even if 26.2-26.4 are blocked.

---

## Related Projects & Credits

**Hardware-Assisted Bypass (Path C):**
- [usbliter8](https://github.com/paradigmshift-dev/usbliter8) by Paradigm Shift (June 2026): unpatchable SecureROM exploit for A12/A13 chips. Requires RP2350 microcontroller and DFU mode. tr4mpass v2.2+ can use a usbliter8-exploited device for activation bypass via Path C. See the usbliter8 repository for setup instructions.

**Community Ports:**
- [Windows/MSYS2 native port](https://github.com/tling0001/tr4mpass-windows-msys2) by tling0001: full native Windows support using MSYS2 UCRT64 and high-resolution timers. Too invasive to merge (30 files modified), maintained as a separate fork for users who need native Windows without WSL.

**Acknowledgments:**
- [gaster](https://github.com/0x7ff/gaster): A11 stall timing (10-50ms range) adopted in v2.1.1. Apache 2.0 licensed.
- [ipwndfu](https://github.com/axi0mX/ipwndfu) by axi0mX: original checkm8 proof of concept.
- [checkm8](https://theapplewiki.com/wiki/Checkm8_Exploit) by axi0mX: the bootROM vulnerability that makes Path A possible.

---

## References

### Open-Source Tools and Libraries

| Project | Used for |
|---------|----------|
| [gaster](https://github.com/0x7ff/gaster) | checkm8 exploit in C: chip offsets, ROP chains, exploit stages, shellcode |
| [ipwndfu](https://github.com/axi0mX/ipwndfu) | Original checkm8 reference (Python): payload structure, heap spray |
| [libimobiledevice](https://github.com/libimobiledevice/libimobiledevice) | Device communication, lockdownd, mobileactivation API |
| [libideviceactivation](https://github.com/libimobiledevice/libideviceactivation) | Activation record handling, drmHandshake protocol |
| [go-ios](https://github.com/danielpaulus/go-ios) | mobileactivation module: session protocol, handshake sequence |
| [pymobiledevice3](https://github.com/doronz88/pymobiledevice3) | Python reference for activation protocol and mobile services |
| [checkra1n / PongoOS](https://github.com/checkra1n/PongoOS) | Pre-boot execution environment, jailbreak reference (A5-A11) |
| [palera1n](https://github.com/palera1n/palera1n) | Modern checkm8 jailbreak, ramdisk builder |
| [jbinit](https://github.com/tihmstar/jbinit) | iOS booter ramdisk creator for checkm8 devices |
| [Lockra1n](https://github.com/alwaysappleftd/Lockra1n_v2.0) | Untethered iCloud bypass reference (iOS 15-16.7.8) |
| [LIBRE-HACKTIVATOR](https://github.com/i3T4AN/LIBRE-HACKTIVATOR_iOS_12-16) | Deletescript reference: per-iOS cleanup scripts |
| [iOS-Hacktivation-Toolkit](https://github.com/Hacktivation/iOS-Hacktivation-Toolkit) | Per-version mobileactivationd patching |
| [Onii_Ramdisk](https://github.com/LinhOnii/Onii_Ramdisk) | Free iCloud bypass ramdisk tool |
| [img4tool](https://github.com/Tihmstar/img4tool) | IMG4 firmware container extraction |
| [iBoot64Patcher](https://github.com/Tihmstar/iBoot64Patcher) | Bootloader patching for ramdisk loading |
| [ramdiskutil](https://github.com/cfw-project/ramdiskutil) | iOS restore ramdisk customization |
| [iExtractor](https://github.com/malus-security/iextractor) | Automated IPSW firmware extraction |

### Security Research and Disclosures

| Source | Relevance |
|--------|-----------|
| [VU#346053: iOS Activation Flaw](https://github.com/JGoyd/iOS-Activation-Flaw) | Unpatched XML injection at humb.apple.com (iOS 26.3+ bypass vector) |
| [Full Disclosure: iOS Activation Flaw](https://seclists.org/fulldisclosure/2025/Jun/27) | Original public disclosure of VU#346053 (June 2025) |
| [CVE-2019-8900: checkm8](https://theapplewiki.com/wiki/Checkm8_Exploit) | BootROM use-after-free (A5-A11) |
| [CVE-2023-41991: CoreTrust](https://theapplewiki.com/wiki/CoreTrust) | Code signing bypass (patched iOS 17.0.1) |
| [CVE-2026-20687: Kernel UAF](https://support.apple.com/en-us/100100) | IOCommandGate use-after-free via AppleKeyStore (iOS 26.1-26.3) |
| [CVE-2026-28859: WebKit Sandbox Escape](https://support.apple.com/en-us/100100) | Memory handling sandbox escape (patched iOS 26.4) |

### Apple Documentation

| Source | Covers |
|--------|--------|
| [Apple Activation Lock](https://support.apple.com/en-us/108794) | Official activation lock documentation |
| [Apple Security Bounty](https://security.apple.com/bounty/) | Bug bounty program this research falls under |
| [Secure Enclave](https://support.apple.com/guide/security/sec59b0b31ff) | SEP architecture and activation state storage |
| [The Apple Wiki: Firmware Keys](https://theapplewiki.com/wiki/Firmware_Keys) | IPSW decryption keys for ramdisk extraction |
| [The iPhone Wiki: Activation Token](https://www.theiphonewiki.com/wiki/Activation_Token) | Activation record plist format and fields |
| [The iPhone Wiki: WildcardTicket](https://www.theiphonewiki.com/wiki/WildcardTicket) | Activation ticket structure (TEA-CBC encryption) |
| [The iPhone Wiki: Setup.app](https://www.theiphonewiki.com/wiki//Applications/Setup.app) | Setup Assistant paths targeted by deletescript |
| [Albert Server](https://theapplewiki.com/wiki/Albert) | Apple's activation server endpoints |

### Analysis and Articles

| Source | Topic |
|--------|-------|
| [GBHackers: iOS Activation Flaw](https://gbhackers.com/apple-ios-activation-flaw-enables-injection/) | VU#346053 technical analysis |
| [CyberSecurity News: Activation Vulnerability](https://cybersecuritynews.com/apples-ios-activation-vulnerability/) | VU#346053 impact analysis |
| [checkm8 Deep Dive (Medium)](https://medium.com/@saadanashraf86/the-unpatchable-flaw-a-deep-dive-into-apples-dfu-mode-and-the-checkm8-exploit-0d3dae2a2075) | checkm8 exploit mechanics |
| [Zimperium: checkm8 Analysis](https://zimperium.com/blog/zimperium-analysis-of-checkm8) | Security industry analysis |
| [Habr: checkm8 Technical Analysis](https://habr.com/en/companies/dsec/articles/472762/) | Detailed DFU UAF breakdown |
| [Black Hat 2016: Demystifying the SEP](https://blackhat.com/docs/us-16/materials/us-16-Mandt-Demystifying-The-Secure-Enclave-Processor.pdf) | Secure Enclave architecture |
| [Dynastic Research: iOS Codesign Bypass](https://research.dynastic.co/2019/03/01/codesign-bypass) | CoreTrust/AMFI bypass history |

### Commercial Tools Analyzed

| Tool | Version | What we extracted |
|------|---------|------------------|
| Checkm8.info Software | 9.5 | Two-section architecture (A5-A11 vs A12+), DFU exploit flow, FActivation protocol, offline bypass, bundled go-ios, ipwndfu payloads |
| iRemoveTools | 9.5 | A12+ activation APIs, signal/no-signal handling, MobileDeviceFramework usage, mobileactivationd interaction |
