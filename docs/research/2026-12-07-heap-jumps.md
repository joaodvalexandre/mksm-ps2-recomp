# Jumps into the heap at area changes (cloud task 3, 2026-12-07)

Question: three times the game jumped to an address with no generated code while changing area and hung
(`0x4159AC -> 0xF5F080`, `0x3512B0 -> 0x7F7F00FF` loading Tombs Map 1, a list walker at `0x340E88`/`0x340ED0` calling a
function pointer 0xC below its argument, to `0x15E9C14`). Not repeated on demand. No game files here: everything below is
from the runtime sources (pinned PS2Recomp plus `patches/0001-0062`, read on Linux) and the research log. **Nothing was
run against the game.** "Certain" = read in the code; "inferred" = reasoning, to be tested.

## 1. How a branch to an address with no function is handled (certain)

- Every indirect jump or call in generated code reads the register **before** the delay slot, writes `ra`/`rd` first for a
  call, then runs the slot and calls `PS2Runtime::dispatchGuestBranch` (`control_flow_emitter.cpp`, `emitRegisterJump`).
  The target is an exact value, taken at the jump: a stale value can only come from the guest register or memory it was
  loaded from, not from the runtime.
- `dispatchGuestBranch` asks `hasFunction(target)`: a dense table indexed by `(target - base) >> 2`, false for any
  unaligned address (`0x7F7F00FF` is odd: it cannot be code, it is four bytes of data, `7F 7F 00 FF`, as an RGBA colour
  or a texture or vertex byte pattern) and for any aligned address that is not the start of a generated function
  (heap addresses, or the middle of a function).
- On a miss `reportMissingFunction` prints `[guest-branch:missing-target] ...` **only for the first miss of the process**
  (`m_missingFunctionReported`), with registers, the words at `a0`, `s0`, `*(s0+4)` and the vtable `*a0`, and the last
  dispatched PCs (`trace=`). The default policy is `ContinueToTarget`: `ctx->pc = target`, return. The caller returns to
  the dispatcher loop, which looks the PC up again (`lookupFunction`), gets the shared `missingFunction` stub, which sets
  `ctx->pc = target` again. **That is the hang** (inferred from the code, not observed in a debugger): the loop spins on
  the same PC forever, the game thread never runs guest code again, the host threads (GS, window, IOP) keep going, so the
  picture freezes and the game "stops answering" exactly as seen. It is a consequence, not a cause: with
  `MissingFunctionPolicy::Stop` the same event would end the run with the report in the log.
- So the three events are three first reports in three different runs; each log has the `trace=` list and the
  `a0`/`s0`/record/vtable dump. That dump is the best evidence we have and it was not kept in `docs/MKSM.md` (only the
  addresses were). **Ask for those three log lines first.**

## 2. What the runtime itself can write into game memory (certain unless marked)

| Writer | Where | Concurrency |
|---|---|---|
| Runtime heap (`guestMalloc`: SIF command packets, GS upload packets, MPEG callback data, thread stacks when the game passes none) | the private heap `0xA0000-0x100000` (`mksm_overrides.cpp`, patch 0020), 384 KB below the ELF | any thread, one mutex |
| EE invocation stacks (interrupt-style handlers: SIF commands, DMAC/INTC handlers) | `0x1F40000-0x1FE0000`, 16 KB each, one per (thread, depth), never released (`reserveAsyncCallbackStack`) | game thread |
| RPC packet / server pools, TLS, boot-mode pools | `0x1F00000-0x1F30000` | `rpcAlloc*` round-robin, zeroes the slot it hands out |
| The game's heap | up to `0x1F00000` (game `sbrk` is `hostSbrk`, limit `gameHeapLimit()`; 1 MB less than on the console) | game thread |
| IOP -> EE data (`IopHost::writeGuest` / `zeroGuest`: RPC receive buffers, `sceSifSetDma` chains, `isceSifSendCmd` extra payload, mcserv replies) | **any address the IOP module names**, checked only to be inside RAM (`guestRange`) | game thread before 0062, IOP thread after |
| GS read-back (`sceGsExecStoreImage`), pad and memory-card stubs | the buffer the game passes | game thread |
| VIF1/GIF worker (patch 0059) | **reads** RAM (copies the chain at DMA start), writes only VU memory and the GS | worker thread |

Consequences:

1. The runtime's own allocations cannot land in the game's heap while the private heap holds: `0xA0000-0x100000` is
   outside both the ELF (`0x100000`+) and the game heap, and `guestFree` of an address that is not a block of the runtime
   heap is a no-op (`findGuestHeapBlockIndexLocked` returns -1). **`guestMalloc` / `guestFree` handing out game memory is
   unlikely** (the case patch 0020 already fixed). What is *not* checked: when the 384 KB are exhausted `guestMalloc`
   returns 0 and callers stop (`dispatchSifCommand` returns false: a SIF command is dropped; GS upload paths skip), so
   a leak there would drop commands silently instead of corrupting memory. A run counter would show it (see section 5).
2. The IOP writes whatever destination the IOP-side module computed. Its content is the *game's* request (the EE passes the
   receive buffer in the RPC), so a write into the heap means the game asked for it. What differs from the console is
   **when**: the IOP emulator completes an RPC / SIF DMA at the call (`sceSifDmaStat` always returns "done",
   `iop_rpc.cpp`), the console completes later. A game that frees or reuses a buffer between issuing an asynchronous
   request and the completion, which is harmless on the console because the transfer ends within microseconds to
   milliseconds, would still be harmless here (earlier completion is never later than the console's), **except** for
   buffers the game reuses *before* it issues the request: no change. The inverse (data arriving *too early* over a
   buffer the game still reads) is the one case this ordering can hurt: e.g. a streamed read into the double buffer the
   game is still decoding. Inferred, not shown.
3. With `0062` the IOP thread writes guest RAM while the game thread runs: a new source of timing differences, but **the
   three events predate 0062** (they are in the "evening" section, 0062 in the "night" one), so 0062 is not the cause,
   though it may change how often it happens. The VIF1 worker (0059) was already there; it does not write RAM.

## 3. Candidates, most likely first

1. **A game-side stale pointer / uninitialised memory, exposed by the memory layout** (most likely; inferred).
   All three values are data in a function-pointer slot: a pixel/colour word (`0x7F7F00FF`), and two heap addresses
   (`0xF5F080`, `0x15E9C14`) one expects from a node's `next`/`data` field read at the wrong offset ("a pointer 0xC below
   its argument" is a list node whose link is at a different offset from what the walker assumes: a node freed and
   reused as another type, or a list not yet initialised). It happens at **area changes**, when the game frees one area's
   objects and builds the next one's, which is where use-after-free and double-free bugs of the game show. They are
   harmless on the console when the freed memory still holds the old object (the same deterministic layout), and become
   intermittent here for any difference in **what the game saw**: (a) the heap is 1 MB smaller (`hostSbrk`, noted in
   `docs/MKSM.md` as "something to remember if it ever runs out"), so fragmentation and the order of reuse differ;
   (b) the contents of memory the game never initialised (the console's RAM after boot is not the runtime's zero fill);
   (c) the order of asynchronous events (IOP replies, SIF commands, vblank callbacks) that the game's loader state
   machine can race against itself. Test: log the `trace=` of the report and the node (`s0`, `*(s0+4)`).
2. **An asynchronous completion arriving at a different time** (inferred). Area loads are streamed by the IOP (sector
   reads, `MKSM_ISO`); the game polls RPC / SIF state. `sceSifDmaStat` returns done at once, RPC completion flags are
   written in the same call. A loader state machine that assumes "the read is not complete before N ms" (rather than
   checks) would see the data early. Same test as above: the `[guest-trace]` entries show an IOP write over the node
   shortly before the jump.
3. **EE interrupt-style handlers running at an unsafe point** (inferred, needs the log). SIF command handlers and DMAC /
   INTC handlers run as `GuestInvocation`s queued on the current thread, entered by unwinding the generated function with
   `EeDispatcherTransfer` at a checkpoint (`checkpointDue` in `dispatchGuestBranch`, backward edges). Registers live in
   `ctx`, so the interrupted function resumes from `ctx->pc`; the risks are a handler running while the game has
   interrupts disabled (patch 0048 made DI honoured for the EE; sbrk's DI/EI pair is replaced natively and does not
   touch it) and a handler that returns with a clobbered register the console's handler save/restore would keep
   (`invocation.context = runtime->cpu()` copy, `sp` set from the 16 KB invocation stacks). A handler that writes the
   heap (list insertion at interrupt level) while the game walks the same list at thread level is exactly "a list
   walker calling a pointer 0xC below its argument". Look for `trace=` showing a handler address just before.
4. **Resource exhaustion** (low): invocation stacks are never released (a leak of 16 KB per (thread, depth), 40 in all
   before `EE invocation stack space exhausted` throws), the RPC pools wrap and zero a slot that may still be in use
   after 1024 packets / 512 servers (`rpcAllocPacketAddr`). Both would show as other errors first (a thrown
   `runtime_error`; zeroed RPC state), not as a branch to the heap.
5. **A race in the runtime** (low): `m_activeRdram` and the other host state the IOP thread reads, the unlocked paths
   listed by the 0062 audit (`docs/research/2026-12-07-iop-thread-audit.md` on `cloud/2026-12-07-iop-thread-audit`).
   Those could corrupt IOP-side state, not the EE's function pointers, and predate-0062 events rule 0062 out anyway.

## 4. Things that do not explain it

- The dispatch itself (target read before the slot, `ra` set first), and the dense function table: a wrong lookup would
  give a wrong *existing* function, not a miss on a heap address.
- The VIF1/GIF worker: reads only, copies the chain at DMA start (test "the game may reuse the buffer now").
- `guestFree` of game memory: ignored (see consequence 1).

## 5. What a Windows run should log to tell them apart

`PS2X_TRACE_GUEST_WRITES=1` (patch 0064, off by default) keeps a ring of 512 entries: every `IopHost::writeGuest` /
`zeroGuest` (address, size, thread index) and every `guestMalloc` / `guestFree`. At the **first** missing-target report
it prints `[guest-trace]` lines for the entries overlapping `a0`, `s0`, `v0`, `v1` and the target (±0x40 around each; the
list node is the register the walker holds), then the last 8 entries. Reading it:

- An `iop-write` or `zero` entry overlapping the node, a few entries before the end, on a thread other than the game's
  (thread index order: the first thread that records is index 0): **candidate 2** (the IOP wrote over live game data);
  its address and size name the module request.
- A `malloc`/`free` of the runtime heap overlapping a game address: the private heap overlap (candidate 5 of section 2,
  not expected). Any `malloc` with address 0: the runtime heap is full.
- Nothing overlapping: the runtime did not touch the node; **candidate 1 or 3**. Then the existing `trace=` (last
  dispatched PCs) and `vtbl[]`/`record[]` dump decide: a handler entry in `trace=` means 3; a plain game call chain means 1.
  Running once more with `PS2X_IOP_THREAD=0` and the same save helps separate 2 from 1.

Also useful with no new code: keep the three full `[guest-branch:missing-target]` lines when it happens again (they are in
`logs\run_err.log`), and set the policy to `Stop` (a one-line change in the override module) so a hang becomes a clean exit
with the log intact.
