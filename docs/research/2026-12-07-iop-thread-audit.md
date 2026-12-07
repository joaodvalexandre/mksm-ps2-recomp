# IOP thread (patch 0062): thread-safety audit

Cloud run, 2026-12-07. Read-only audit of the tree with patches 0001-0062 applied (`ps2xRuntime/src/lib/ps2_runtime.cpp`,
`ps2_iop_host.cpp`, `ps2_spu2_output.cpp`, `Kernel/Syscalls/*`). "Certain" = read in the code; "inferred" = follows from
the code but was not run; nothing here was run against the game (no ELF, no GPU on the cloud).

## Model

Two threads touch the IOP: the game thread (EE calls: RPC, SIF DMA, modules, IOP memory, debug snapshot) and the IOP
thread (`iopThreadLoop`, every 1 ms). `m_iopMutex` (recursive) is held by whoever runs the IOP or calls into it. Every
`IopHost` callback made while the IOP runs therefore runs with `m_iopMutex` held, on whichever thread runs the IOP.
Everything the callbacks touch that is also touched by the EE *without* `m_iopMutex` is a candidate race.

## Callbacks of `IopHost`, one by one

| Callback | Shared state | Verdict |
|---|---|---|
| `readGuest`/`writeGuest`/`zeroGuest` | RDRAM bytes; `m_activeRdram` | `m_activeRdram` is only written by `CallScope`, and every `enterCall` caller takes `lockIop()` first (certain: 5 call sites, all in `ps2_runtime.cpp`) so IOP thread and EE never see it change under them. RDRAM itself is written concurrently with the EE: as on hardware (the IOP DMA/CPU writes while the EE runs), no tracking of dirty ranges exists on either thread (`ps2TraceGuestRangeWrite` is a trace only). Not a bug of 0062. |
| `readIopMemory`/`writeIopMemory`/`zeroIopMemory`/`normalizeIopAddress` | IOP RAM | Re-enter `PS2Runtime::*IopMemory`, which takes `m_iopMutex` (recursive): safe, and cheap when already held. |
| `allocateIopHandle` | `g_rpc_packet_index`, `g_rpc_server_index` (plain `uint32_t`), the pool slot in RDRAM | **RACE (fixed in patch 0063).** The EE draws from the same pools in `sceSifBindRpc` (`RPC.cpp`, `rpcAllocServerAddr`) without `m_iopMutex`. Two `index++` could return the same slot: two descriptors at one address. Also `SifInitRpc` resets both to 0 under `g_rpc_mutex` only. |
| `allocateGuest`/`freeGuest` | `m_guestHeapMutex` | Locked in `guestMalloc`/`guestFree`: safe. The heap itself is private to the runtime when `setPrivateGuestHeap` is in force (the MKSM build), so the game's own heap is not shared. |
| `audioCommand` | `PS2AudioBackend::onSoundCommand` | `play()` takes `m_mutex`; `onSoundCommand` reads `m_mostRecentSampleKey` without it, while `onVagTransferFromBuffer` (EE, `FileIO.cpp:80`) writes it. A torn/stale 32-bit read: the wrong sample may be picked for one voice at worst. Benign on x86 (aligned 32-bit), UB formally. Not changed (the host audio backend is not used by the sound path of this port; the SPU2 mixes in the IOP). |
| `hostPath`/`translateGuestPath`/`openHostFile`/`hostFileSize`/`readHostFile`/`closeHostFile` | `m_hostFiles` under `m_hostFileMutex`; `getIoPaths()` (static, written once by `setIoPaths` before the run); `vfs()` | Safe. |
| `memoryCard` | the `sceMc*` stubs: `g_mcStateMutex` guards the state; a local `R5900Context` | Safe (certain: the mutex is in `MemoryCard.cpp`). |
| `hasGuestFunction` | `hasFunction` | Read of the function table, written at load time only (inferred: nothing registers functions at run time except `bindAddressHandler` before the run). |
| `invokeGuestFunction` | none (returns false) | n/a |
| `sendSifCommand` | `queueIopSifCommand` on the IOP thread (own mutex), `dispatchSifCommand` otherwise | Safe. Liveness note: `drainIopSifCommands` runs only from `advanceIopEeCycles` on the game thread, i.e. when the EE accounts cycles. A game thread that sits in a host wait without accounting cycles delays the EE's SIF command handlers (inferred; the EE scheduler accounts cycles at its checkpoints, so not seen in practice). |
| `log` | `std::cerr` | Interleaved lines at worst. |

## Runtime paths that reach `m_iopSubsystem` without the lock

Every use in `ps2_runtime.cpp` is under `lockIop()`, except `~PS2Runtime` (`reset()` after `stopIopThread()` joined the
thread: safe) and `PS2Runtime()` (before the thread exists). `iopSubsystem()` has no public accessor. `setSoundSink` is
called in the constructor. No unlocked path found.

## SPU2 output ring (`ps2_spu2_output.h`)

Single writer: `writeFrames`/`framesWanted` are called only from `iop_libsd.cpp` while the IOP runs, i.e. under
`m_iopMutex`, one thread at a time (the IOP thread, or the game thread when `PS2X_IOP_THREAD=0`, never both). The
non-atomic members `m_clockDriven`, `m_clockStartNs`, `m_clockFrames`, `m_trace*` belong to that writer; the device
thread reads only atomics (`m_written` acquire, `m_discardTo`, `m_lastReadNs`). `m_discardTo` is written by the writer and
read by `read()`: it is monotonic and `read()` takes the max, fine. The writer only ever *reads* `m_read` (via
`readPosition()`). The single-writer assumption holds. One caveat: `stats()` is atomic-only; `traceLine` is the writer's.

## Shutdown and reset

- `~PS2Runtime`: `stopVif1Worker`, `requestStop`, `stopIopThread` (join), `stopSpu2Stream`, then `m_iopSubsystem.reset()`.
  The IOP thread can no longer run when the IOP and its host go away; the audio thread has stopped reading the ring
  before the ring goes. Order is right (certain).
- `iopThreadLoop` is not wrapped in a try/catch: an exception from IOP code on that thread calls `std::terminate`
  where the game thread would have unwound into the runtime's handler (inferred; no IOP code is known to throw).
- `resetIop`/`m_iopSubsystem->reset()` take `m_iopMutex`, so the thread is excluded. `resetIop` zeroes
  `m_iopPendingEeCycles` but not `m_iopEeCyclesRun`: harmless (the cycle counters are deltas against the EE's count).
- `startIopThread` runs on the first `advanceIopEeCycles`, from whichever host thread the EE scheduler runs the guest on;
  `m_iopThreadMode` and `m_eeCyclesAccounted` are plain, written by the one thread running the EE at a time (the
  scheduler's hand-off orders them). `setIopThreadEnabled` writes `m_iopThreadMode` without a lock: used by tests only.

## Lock order (inferred)

IOP thread: `m_iopMutex` -> {`m_guestHeapMutex`, `g_mcStateMutex`, audio `m_mutex`, `m_hostFileMutex`, `m_iopSifMutex`}.
Game thread: `g_rpc_mutex` -> `m_iopMutex` (`canBindIopRpc` from `SifBindRpc`); `m_iopMutex` -> the same leaf
locks. No leaf lock calls back into `m_iopMutex`, and the IOP thread takes neither `g_rpc_mutex` nor
`g_sif_call_rpc_mutex` (it hands SIF commands over instead), so no cycle was found.

## Result

One clear race (RPC pool indices), fixed in `patches/0063-rpc-pool-index-atomic.patch` with a test that draws 512 server
descriptors from two threads and requires 512 distinct slots. One benign torn read (`m_mostRecentSampleKey`), one
liveness remark and one robustness remark, not changed. TSan was not run (see `docs/cloud-notes.md`).
