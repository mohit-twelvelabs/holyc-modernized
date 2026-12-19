# Performance

`src/bench/run.sh` builds `src/bench/kernels.c` and Lua 5.4 (running
`src/bench/work.lua`) three ways: `cc -O2 -ffp-contract=off`, `hcc`, and
`hcc -O`. It checks that all three print the same result, then times them.
The three builds alternate on every round and the best of N rounds is kept,
so a change in machine load falls on all of them alike.

```sh
./src/bench/run.sh -n 5          # every kernel, best of 5
./src/bench/run.sh -n 9 lua      # just Lua
```

![hcc -O vs cc -O2](../assets/benchmarks.svg)

On an Apple Silicon Mac (hcc -O time / cc -O2 time; lower is better):

| kernel | what it does | hcc -O / cc |
|---|---|---|
| sieve | prime sieve over a byte array | 0.95× |
| fnv | FNV-1a hashing | 1.12× |
| interp | a small bytecode interpreter | 1.13× |
| nbody | n-body simulation in doubles | 1.56× |
| matmul | matrix multiply | 1.59× |
| lua | Lua 5.4 running a script | 1.83× |
| sort | quicksort | 1.91× |
| fib | naive recursive Fibonacci | 1.99× |

Expect ±10% between runs. Identical code can move by that much when the
code around it changes size.

## What made it faster

| Change | Effect |
|---|---|
| Register sharing between locals whose lives never overlap (`-fno-reg-share` turns it off) | luaV_execute stack stores 606 → 205, loads 1035 → 176; Lua 1.12 s → 1.06 s |
| Frame slots past x29's reach addressed from `sp` in one instruction | luaV_execute 7431 → 5902 instructions; Lua about 9% faster |
| An `int` index reads its promoted local's register directly | fewer `sxtw` |
| AArch64 peephole: `ldr w` + `sxtw` → `ldrsw`, redundant zero-extends dropped | fewer instructions in every loop that indexes |
| A switch with more than 8 cases becomes a binary search tree | O(log n) dispatch without jump tables |
| d22–d31 as free float registers | fewer float spills |

## What is left

- **Inlining.** hcc inlines only small single-block functions. Building
  Lua with clang `-fno-inline` makes it about 12% slower, so a general
  inliner is the largest remaining win.
- **Loop-invariant hoisting.** matmul recomputes `i * n` on every inner
  iteration.
- **Values live across calls** still have only the 10 callee-saved
  registers. In Lua's interpreter loop all 10 hold loop-wide values.
- **x86_64** does not promote locals to registers yet.
