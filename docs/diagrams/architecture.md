<!-- tr4mpass architecture overview -->

```mermaid
flowchart TD
    classDef entry fill:#2d6a4f,stroke:#1b4332,color:#fff
    classDef core fill:#1d3557,stroke:#0d1b2a,color:#fff
    classDef pathA fill:#e76f51,stroke:#c1440e,color:#fff
    classDef pathB fill:#6a1b9a,stroke:#4a148c,color:#fff
    classDef lib fill:#495057,stroke:#212529,color:#fff

    subgraph ENTRY["Entry Point"]
        S["start.sh<br/>OS detect, deps install,<br/>DFU guide, device detection"]:::entry
    end

    subgraph CORE["Core"]
        M["main.c<br/>CLI parsing, orchestration,<br/>path selection (A5-A11 → A, A12+ → B)"]:::core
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

    subgraph LIBS["Shared Libraries"]
        L1[libusb]:::lib
        L2[libimobiledevice]:::lib
        L3[libplist]:::lib
        L4[OpenSSL]:::lib
        L5[libcurl]:::lib
    end

    S --> M
    M --> PA1 & PB1
    PA1 --> PA2 --> PA3
    PB1 --> PB2 --> PB3
    PA3 --> L1 & L4
    PB3 --> L1 & L2 & L3 & L4 & L5
```
