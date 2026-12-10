# xmip-core-contract-c_cpp

An example, and no part of Xmip: a content contract written twice, once in C
and once in C++, each a shared library of its own that a node opens through
the module boundary, `include/xmip_module.h` in
[xmip-core-abi](https://github.com/xmip-io/xmip-core-abi) (architecture
decision record ADR-0012). The owner, 2026-11-28: *contract-c and
contract-cpp can be in contract-c_cpp*. It is Apache-2.0, so a module made
from it stays its author's (ADR-0023, amendment 2026-11-28).

## What it shows

The two files lie side by side in `src/`, and either builds alone:

- `src/contract.c`, in C23, is the reference the Go, Java and Python
  examples follow. It exports `xmip_create_module_v1`, refuses a host of
  another application binary interface (ABI) version with the module left
  untouched, and fills the contract table: the lifecycle (configure, start,
  stop), `load` keeping the descriptor a Location binds, `validate` reading
  the Stream to its end through the host's reader, and `implies` answering
  that descriptor back.
- `src/contract.cpp`, in C++23, keeps the same table in plain C under
  `extern "C"` and puts a class behind it that holds the state. Every entry
  point that can throw, `load` and `validate`, catches and answers a status
  instead (`XMIP_E_CAPACITY` when memory runs out), so no C++ exception ever
  reaches the host.

Each holds every Stream it reads, well-formedness being bytes (ADR-0042
decision 1). A contract with a real standard replaces its judging function
and keeps the rest.

## Where it stands

Mounted at `example/contract-c_cpp` (ADR-0016, amendment 2026-11-28). A
module of one's own is an external module its author compiles (ADR-0042,
amendment 2026-11-05), and C and C++ run as native code with none of Rust's
checks, which is why none of Xmip's own modules is written in them (ADR-0042,
amendment 2026-10-05). Either file compiles as a shared library with
`module/foundation/abi/include` on the include path: C with `/std:clatest`
(MSVC) or `-std=c2x` (GCC 13, Clang), C++ with `/std:c++23` (MSVC Build
Tools 14.52) or `-std=c++23` (GCC 13). Nothing in the estate builds or loads
it yet (open problem 236).
