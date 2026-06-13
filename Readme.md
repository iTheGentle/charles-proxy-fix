# Charles Proxy SIGBUS Crash Fix (macOS 26, Apple Silicon, SIP disabled)
 
## The Problem
 
On macOS 26 (Darwin 25.5.0) with SIP disabled on Apple Silicon, Charles Proxy
fails to launch. It crashes immediately on startup with:
 
```
SIGBUS (0xa) at pc=..., pid=..., tid=...
Problematic frame:
V  [libjvm.dylib+...]  CodeHeap::allocate(unsigned long)+...
```
 
This happens regardless of which JDK version is used (tried 17, 21, and 25 —
all bundled and system-installed). The crash always occurs during early JVM
bootstrap, inside `initial_stubs_init()` -> `BufferBlob::create()` ->
`CodeCache::allocate()` -> `CodeHeap::allocate()`.
 
### Root Cause
 
The crash is `SIGBUS` with `si_code: BUS_ADRALN` (alignment fault) hitting a
store instruction (`str w21, [x0]`) into a freshly `mmap`'d `MAP_JIT` code
heap page.
 
This is a known interaction (see OpenJDK bug JDK-8326663) that specifically
manifests on **aarch64 with SIP disabled**. With SIP enabled, the JIT
entitlement (`com.apple.security.cs.allow-jit`) grants the JVM an implicit
exception to macOS's W^X (write XOR execute) memory protection during code
heap initialization. With SIP disabled, that implicit exception is no longer
applied consistently, so the JVM's segmap initialization writes into a page
that the kernel has not (yet) marked writable — causing `SIGBUS`.
 
Re-signing Charles with the JIT/unsigned-memory entitlements does **not**
fix this, because the issue is a kernel-level page protection state, not a
missing entitlement declaration.
 
## The Fix
 
`fix.c` is a small dylib injected via `DYLD_INSERT_LIBRARIES` that works
around the kernel behavior at runtime, without recompiling the JDK:
 
1. **Disables JIT write-protection for the thread** on load, via
   `pthread_jit_write_protect_np(0)`. On Apple Silicon, `MAP_JIT` pages
   toggle between writable and executable per-thread via this API — when
   SIP is disabled, the JVM's own calls to this API don't take effect
   correctly during early bootstrap, so we call it ourselves before the
   JVM gets a chance to fault.
2. **Installs a `SIGBUS` handler on an alternate signal stack**
   (`SA_ONSTACK`). If the JVM still faults on a `MAP_JIT` page during
   `CodeHeap::allocate`, the handler:
   - re-disables JIT write protection for the faulting thread
   - `mprotect`s the surrounding page range to `PROT_READ|PROT_WRITE|PROT_EXEC`
   - returns, allowing ARM64 to retry the faulting instruction
The alternate signal stack is required — without it, the handler can itself
fault on a corrupted/protected stack and the process silently deadlocks
instead of recovering.
 
## Usage
 
```bash
clang -dynamiclib -arch arm64 -o /tmp/fix_codeheap.dylib fix.c
DYLD_INSERT_LIBRARIES=/tmp/fix_codeheap.dylib /Applications/Charles.app/Contents/MacOS/Charles
```
 
Wrap this in a shell script or app bundle for convenience.
