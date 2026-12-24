<!-- Path B: session activation flow (A12+, iOS 12-26.1) -->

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
