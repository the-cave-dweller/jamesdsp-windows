# Origin of the engine and changes to it

`libjamesdsp/` is the library of [JamesDSPManager](https://github.com/james34602/JamesDSPManager) by James Fung
(GPLv2 or later, see `libjamesdsp/LICENSE` when present and the notices in each file), in the copy that
[JDSP4Linux](https://github.com/Audio4Linux/JDSP4Linux) maintains, with the portability fixes of jdsp4mac.
`glue/` comes from [RootlessJamesDSP](https://github.com/timschneeb/RootlessJamesDSP) (GPLv3).

Changes made here:

| File | Change |
| --- | --- |
| `jdsp/jdspController.c` | Unix headers only outside of Windows. Scratch buffers sized for devices under 44.1 kHz, where the internal block is longer than the one of the device (it wrote past the end). |
| `jdsp/generalDSP/spectralInterpolatorFloat.c` | The last reciprocal read one element past the list. |
| `jdsp/Effects/eel2/cpthread.c` | `pthread_detach` returns a value. |
| `jdsp/Effects/eel2/nseel-compiler.c` | `NSEEL_set_host_functions(0)` hides the script functions that reach the disk (`ls`, `cd`, `evalFile`, `writeWavToFile`, `decodeWavFromFile`, `decodeFLACFromFile`, `base64_encodeF2F`, `base64_decodeF2F`). The audio effect uses it. |
| `glue/JdspImpResToolbox.c` | Files read by UTF-8 path. Mono responses in minimum phase wrote before a heap block. Converted responses keep their gain (at 44.1 to 48 kHz they became 0.7 dB louder). Explicit init and free instead of library constructors. |
| `glue/PrintfStdOutExtension.*` | Formats the messages and hands them to the host. |

The build defines `CUSTOM_CMD` and `JD_SINGLE_STAGE_CONVOLUTION`, and includes `glue/compat.h` before every file.
