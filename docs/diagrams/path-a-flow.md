<!-- Path A: checkm8 exploit chain (A5-A11, any iOS) -->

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
