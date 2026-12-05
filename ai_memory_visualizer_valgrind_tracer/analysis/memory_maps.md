# Memory Maps — Stack, Heap, Aliasing and Lifetimes

Programs analysed: `stack_example.c` (mandatory), `aliasing_example.c` (mandatory), `heap_example.c` (optional, included).

## Environment and method

| Item | Value |
|---|---|
| OS / kernel | Ubuntu 24.04, Linux x86-64 |
| Compiler | gcc 13.3.0, flags from the Makefile: `-Wall -Wextra -Werror -pedantic -std=gnu89 -g` |
| libc | glibc 2.39 |
| Tools | `make`, normal runs, `objdump -d` (frame layout), `gdb` (register / frame check), Valgrind 3.22 (only to confirm, see `valgrind_analysis.md`) |

Method:

1. Build with `make`, run every program **without** Valgrind.
2. Mark every point where memory state changes (function entry/exit, recursion, `malloc`, `free`, pointer assignment).
3. Ask an AI assistant (Claude) to produce a step-by-step memory map for each program.
4. Check every AI claim against the source, the printed addresses, and the disassembly. Corrections are listed at the end of each section and summarised in [AI review](#ai-review--errors-found-and-corrected).

Build note: with gcc 13, `make` **fails** on `aliasing_example.c` because gcc's `-Wuse-after-free` (enabled by `-Wall`) is promoted to an error by `-Werror`:

```
aliasing_example.c:42:36: error: pointer 'b' used after 'free' [-Werror=use-after-free]
aliasing_example.c:44:6:  error: pointer 'b' used after 'free' [-Werror=use-after-free]
aliasing_example.c:45:34: error: pointer 'b' used after 'free' [-Werror=use-after-free]
```

So the compiler already proves the bug statically. To observe it at runtime I built that one file without `-Werror`:

```bash
make stack_example heap_example crash_example
make aliasing_example CFLAGS="-Wall -Wextra -pedantic -std=gnu89 -g"
```

Notation used below:

- **[S]** = object in the stack (automatic storage, lifetime = the enclosing function call).
- **[H]** = object in the heap (allocated storage, lifetime = from `malloc` until `free`).
- **[R]** = read-only data (`.rodata`, string literals, static storage, lifetime = whole program).
- `p ──► X` = pointer `p` holds the address of object `X`.
- Stack addresses grow **down**: a deeper call has a **lower** address.

---

## 1. `stack_example.c` — recursion and stack frames

### 1.1 Observed output (normal run, ASLR on)

```
[enter] depth=0  &local_int=0x7fffae71dc84 local_buf=0x7fffae71dc90  &marker=0x7fffae71dcd4
[enter] depth=1  &local_int=0x7fffae71dc54 local_buf=0x7fffae71dc60  &marker=0x7fffae71dca4
[enter] depth=2  &local_int=0x7fffae71dc24 local_buf=0x7fffae71dc30  &marker=0x7fffae71dc74
[enter] depth=3  &local_int=0x7fffae71dbf4 local_buf=0x7fffae71dc00  &marker=0x7fffae71dc44
[exit]  depth=3  &local_int=0x7fffae71dbf4 local_buf=0x7fffae71dc00  &marker=0x7fffae71dc44
[exit]  depth=2  &local_int=0x7fffae71dc24 ...                       &marker=0x7fffae71dc74
[exit]  depth=1  &local_int=0x7fffae71dc54 ...                       &marker=0x7fffae71dca4
[exit]  depth=0  &local_int=0x7fffae71dc84 ...                       &marker=0x7fffae71dcd4
```

(Absolute addresses change every run because of ASLR; the **differences** between them do not.)

### 1.2 Frame layout (from `objdump -d`, confirmed with `gdb`)

`walk_stack` reserves `sub $0x20,%rsp`; `dump_frame` reserves `sub $0x40,%rsp`. Both have a stack-protector canary at `rbp-0x8` (Ubuntu builds with `-fstack-protector-strong`; `local_buf` is a char array and `&marker` is taken).

```
walk_stack frame (48 bytes = 8 ret addr + 8 saved rbp + 32 locals)
  rbp+0x08  return address
  rbp+0x00  saved rbp of caller
  rbp-0x08  stack canary
  rbp-0x0c  int marker            <- &marker
  rbp-0x14  int depth   (parameter copy)
  rbp-0x18  int max_depth (parameter copy)

dump_frame frame (80 bytes = 8 ret + 8 saved rbp + 64 locals)
  rbp+0x08  return address
  rbp+0x00  saved rbp
  rbp-0x08  stack canary
  rbp-0x20  char local_buf[16]    (rbp-0x20 .. rbp-0x11)
  rbp-0x28  int *p_local          (= rbp-0x2c, i.e. &local_int)
  rbp-0x2c  int local_int
  rbp-0x38  const char *label     (parameter copy)
  rbp-0x3c  int depth             (parameter copy)
```

This explains the numbers printed:

- `&marker` moves by **0x30 (48) bytes** per recursion level: exactly one `walk_stack` frame.
- `local_buf - &local_int = 0xc` (`-0x20` vs `-0x2c`): `local_buf` is at a **higher** address than `local_int` even though it is declared after it. The compiler chooses slot order; declaration order says nothing about address order.
- `p_local == &local_int` on every line: `p_local` is a **stack pointer to a stack object in the same frame** (an alias of `local_int`).

### 1.3 Step-by-step memory map

Addresses below are written as offsets of the last 3 hex digits from the run above (`…dcd4` etc.).

**Step 0 — `main` running.** `[S] main` frame only. String literals `"enter"`, `"exit"` and the format strings are **[R]**, not on the stack. No heap object is created by the program itself (the only heap block in the process is the 4096-byte `stdout` buffer that `printf` allocates internally; see `valgrind_analysis.md`).

**Step 1 — `walk_stack(0,3)` entry.**

```
[S] main
[S] walk_stack#0   depth=0 max_depth=3 marker=0   &marker=…cd4   (rbp=…ce0)
```

**Step 2 — `dump_frame("enter",0)` called from `walk_stack#0`.**

```
[S] main
[S] walk_stack#0   marker=0 @…cd4
[S] dump_frame#e0  label ──► [R]"enter"  depth=0
                   local_int=100 @…c84
                   p_local ──► local_int (…c84)       <- alias inside same frame
                   local_buf @…c90 = {'A','\0', 14 indeterminate bytes}
```

`local_buf[2..15]` are **never written**: they are indeterminate, not zero. The program only prints `local_buf[0]`, so no uninitialised read happens (Valgrind confirms 0 errors).

**Step 3 — `dump_frame` returns.** Its 80-byte frame (…c70 to …cc0) is **dead**. `local_int`, `p_local`, `local_buf` no longer exist. Their bytes are still physically there but they are free stack space, owned by nobody.

**Step 4 — `walk_stack(1,3)` called from `walk_stack#0`.**

```
[S] main
[S] walk_stack#0   marker=0  @…cd4
[S] walk_stack#1   marker=10 @…ca4   (rbp=…cb0)
```

Important: `walk_stack#1` is placed at **the same `rsp`** that `dump_frame#e0` used, so its frame **reuses the memory** of the dead `dump_frame#e0` frame (both have `rbp = …cb0`). Any pointer kept to `dump_frame#e0`'s `local_int` would now point into `walk_stack#1`'s frame — this is exactly why returning or storing the address of a local is a dangling-pointer bug. This program does **not** do that: `p_local` never leaves `dump_frame`, so it is safe.

**Steps 5–8 — recursion continues to depth 3.** The pattern repeats: each `walk_stack#d` is 0x30 bytes below the previous one, and each `dump_frame("enter",d)` temporarily sits under it and then dies.

Maximum stack depth (at `dump_frame("enter",3)`):

```
high addr
[S] main
[S] walk_stack#0  marker=0   @…cd4
[S] walk_stack#1  marker=10  @…ca4
[S] walk_stack#2  marker=20  @…c74
[S] walk_stack#3  marker=30  @…c44
[S] dump_frame#e3 local_int=103 @…bf4, p_local ──► …bf4, local_buf @…c00 = "D"
low addr
```

Five program frames are alive at the same time; all four `marker` variables are alive (each in its own frame), and they do **not** interfere because each call has its own copy.

**Step 9 — base case.** `depth < max_depth` is false at depth 3, no further call. `dump_frame("exit",3)` is called: it gets **exactly the same addresses** as `dump_frame("enter",3)` (`local_int @…bf4`) because `rsp` in `walk_stack#3` is identical at both call sites. It is a **new object** with a new lifetime that happens to occupy the same bytes — not the "same variable surviving". `local_int` is re-initialised to `103`; nothing is carried over.

**Steps 10–12 — unwinding.** `walk_stack#3` returns → its frame (and `marker=30`) dies. Back in `walk_stack#2`, `marker` is still `20` at `…c74`: the deeper calls never touched it. `dump_frame("exit",2)` reuses the space that `walk_stack#3` just released. And so on down to depth 0.

**Step 13 — `walk_stack#0` returns to `main`, `main` returns 0.** All program frames are gone. No heap was allocated by the program, nothing to free.

### 1.4 Lifetime table

| Object | Region | Created | Destroyed | Aliases |
|---|---|---|---|---|
| `marker` (one per depth) | [S] `walk_stack#d` | entry of `walk_stack#d` | return of `walk_stack#d` | none (address only passed to `printf`) |
| `depth`, `max_depth` (params) | [S] copied into frame | entry | return | none |
| `local_int` | [S] `dump_frame` | entry of each `dump_frame` call | return of that call | `p_local` (same frame) |
| `p_local` | [S] `dump_frame` | entry | return | — |
| `local_buf[16]` | [S] `dump_frame` | entry | return | none |
| `"enter"`, `"exit"` | [R] | program start | program end | `label` |

---

## 2. `aliasing_example.c` — aliasing and use-after-free

### 2.1 Observed output (normal run, no Valgrind)

```
a=0x55a47bf202b0 b=0x55a47bf202b0 a[2]=22 b[2]=22
after free(a): b=0x55a47bf202b0 (dangling)
reading b[2]=502389549          <- garbage, NOT 22
wrote b[3]=1234
exit status 0
```

### 2.2 Step-by-step memory map

**Step 1 — `main` entry (lines 24–26).**

```
[S] main: a=NULL  b=NULL  n=5
```

**Step 2 — `make_numbers(5)` (line 30 → lines 6–19).**

```
[S] main:          a=NULL b=NULL n=5
[S] make_numbers:  n=5  i  arr ──► H1
[H] H1: 20 bytes (5 * sizeof(int)) = {0, 11, 22, 33, 44}   (after the loop)
```

`arr` is the only pointer to `H1`, so `make_numbers` temporarily owns it.

**Step 3 — `make_numbers` returns (line 19 → line 30).** The frame dies (`arr`, `i`, `n` destroyed), but `H1` **does not die**: heap lifetime is not tied to any frame. The *value* of `arr` (the address) is copied into `a`. Ownership of `H1` is transferred to `main`/`a`.

```
[S] main: a ──► H1   b=NULL  n=5
[H] H1 (20 B, live): {0, 11, 22, 33, 44}
```

**Step 4 — `b = a;` (line 34).** Only the 8-byte address is copied. **No new heap memory**. `a` and `b` are now **aliases**: two names for the same 20-byte block.

```
[S] main: a ──┐
          b ──┴──► H1 (live) {0, 11, 22, 33, 44}
```

Ownership: there is still **one** block and it must be freed **exactly once**, through either name. Neither pointer "owns more" than the other; the program decides that `a` is the owner.

**Step 5 — line 36.** `a[2]` and `b[2]` read the **same** int at `H1+8` → both print `22`. Valid.

**Step 6 — `free(a);` (line 38).** The lifetime of `H1` **ends**. This affects **both** names, because they refer to the same object:

```
[S] main: a ──┐
          b ──┴──► H1 (FREED — no longer an object)
```

- `a` and `b` still contain `0x…2b0` (`free` cannot change the caller's variables), but **both are now dangling**.
- In glibc 2.39 a freed 20-byte chunk goes into the **tcache**. The allocator **reuses the user bytes** to store its own metadata: offset 0–7 = the safe-linked `next` pointer, offset 8–15 = a random `key` used for double-free detection. Offsets 8–15 are exactly `b[2]` and `b[3]`. I verified this with a separate test program: after `free`, words 0–3 changed and word 4 (`44`) was left intact.

**Step 7 — line 40.** Prints the pointer *value* of `b`. No dereference, so the block is not accessed and Valgrind is silent. (Strictly, the C standard says a pointer's value becomes indeterminate after its object's lifetime ends, so even this is not portable — but it causes no memory access.)

**Step 8 — line 42 `b[2]`.** **Use-after-free read** of 4 bytes at `H1+8`. It prints `502389549` (`0x1DF1C32D`), which is the low half of the tcache `key` — not the old `22`. The value is meaningless and differs from run to run.

**Step 9 — line 44 `b[3] = 1234`.** **Use-after-free write** of 4 bytes at `H1+12`: it overwrites the high half of the allocator's `key` inside free memory. The program does not crash because no later `malloc`/`free` of that size class inspects the chunk before exit. That "nothing happens" is luck, not correctness; in a larger program this corrupts the allocator or another object that reuses `H1`.

**Step 10 — line 45.** Use-after-free read at `H1+12` → prints `1234` (the value just written).

**Step 11 — return 0.** `H1` was freed once → no leak. But the program has three UB accesses.

### 2.3 Lifetime / ownership table

| Object | Region | Created | Destroyed | Pointers to it | Owner / who frees |
|---|---|---|---|---|---|
| `a`, `b`, `n` | [S] `main` | `main` entry | `main` return | — | — |
| `arr`, `i`, `n` | [S] `make_numbers` | call | return (line 19) | — | — |
| `H1` (20 B) | [H] | `malloc`, line 12 | `free(a)`, line 38 | `arr` → then `a` and `b` (aliases) | `main`, freed once via `a` |

Dangling from line 38 onward: **`a` and `b`**.

---

## 3. `heap_example.c` — ownership inside a struct (optional)

`sizeof(Person) = 16` on x86-64: `char *name` (8) + `int age` (4) + 4 bytes padding.

### 3.1 Observed output

```
alice=0x5605c94182b0 name=0x5605c94182d0 age=30
bob=0x5605c94182f0   name=0x5605c9418310 age=41
```

Each block is 0x20 bytes apart: glibc rounds small requests (16 B, 6 B, 4 B) up to a 32-byte chunk including its header.

### 3.2 Memory map after line 52

```
[S] main: alice ──► P1        bob ──► P2

[H] P1 (Person, 16 B)              [H] N1 (6 B) "Alice\0"
    name ──────────────────────►
    age = 30

[H] P2 (Person, 16 B)              [H] N2 (4 B) "Bob\0"
    name ──────────────────────►
    age = 41

[R] "Alice", "Bob" (string literals; copied, not aliased)
```

Ownership: `main` owns `P1` and `P2`. `P1` owns `N1` and `P2` owns `N2` — the **only** pointer to each name block is the `name` field **inside** the struct. `person_new` copies the characters, so `N1`/`N2` do **not** alias the literals.

### 3.3 Deallocation sequence

| Line | Action | State after |
|---|---|---|
| 66 | `free(bob->name)` | `N2` freed. `P2->name` dangling (harmless, `P2` is about to die). |
| 67 | `free(bob)` | `P2` freed. `bob` dangling (never used again). Order child → parent is correct. |
| 69 | `person_free_partial(alice)` → `free(p)` | `P1` freed. **`N1` is still allocated, but the only pointer to it (`P1->name`) was inside `P1`, which no longer exists.** |
| 71 | return | `N1` (6 bytes) is unreachable → **leak due to lost ownership**. |

The error path (lines 54–60) has the same bug: if one `person_new` fails, `person_free_partial` on the other also leaks its `name`.

---

## AI review — errors found and corrected

I prompted the AI with each source file plus its normal output and asked for "a step-by-step stack/heap memory map". Each claim below was checked against the source, the disassembly or a test program.

### Error 1 (stack_example) — "every call gets a brand-new, unique frame further down the stack"

- **AI claim:** each `dump_frame` call is placed below the previous one, so `dump_frame("exit",d)` is at a different address from `dump_frame("enter",d)`, and the stack "only grows" during the run.
- **Evidence:** the output shows `[enter] depth=0` and `[exit] depth=0` print **identical** addresses (`&local_int=…c84`). From `gdb`, `dump_frame#e0` and `walk_stack#1` both have `rbp=…cb0`.
- **Correction:** a frame's address is determined by the caller's `rsp` at the call, not by a counter. `dump_frame("enter",d)` and `dump_frame("exit",d)` are called from the same `walk_stack#d` with the same `rsp`, so they occupy the same bytes. Also, the dead `dump_frame("enter",0)` frame is **reused** by `walk_stack#1`. These are different objects reusing the same storage after the first one's lifetime ended — which is precisely why a pointer to a dead local is dangerous.

### Error 2 (stack_example) — "local_buf is placed after local_int because it is declared after it"

- **AI claim:** locals are stored in declaration order, so `local_buf` should be below `local_int`.
- **Evidence:** `local_buf` is **0xc bytes above** `local_int` (`rbp-0x20` vs `rbp-0x2c`).
- **Correction:** the compiler is free to order stack slots (gcc puts character arrays next to the canary for stack-protector reasons). You must never reason about one local's position from another's.

### Error 3 (aliasing_example) — "after `free(a)` only `b` is dangling; and `b[2]` will still read 22 because free does not erase memory"

- **AI claim (two parts):** (a) `a` was "properly freed" so only `b` is a dangling pointer; (b) the read at line 42 prints the old value `22`.
- **Evidence:** (a) `a` and `b` hold the same address; `free` ends the lifetime of the **object**, not of a variable name. (b) The normal run printed `502389549`, not `22`. Under Valgrind it printed `22` — because Valgrind's replacement `free` puts the block in a quarantine and does not write into it, while glibc's real `free` writes its tcache `next`/`key` metadata into bytes 0–15.
- **Correction:** both `a` and `b` are dangling after line 38. The content of freed memory is unspecified: it depends on the allocator. "It still works / still prints the old value" is an observation of one environment, not a property of the program. The AI generalised from the Valgrind run.

### Error 4 (heap_example) — "Alice's name is *indirectly lost*"

- **AI claim:** since `N1` was reachable only through `P1`, Valgrind will classify it as "indirectly lost".
- **Evidence:** Valgrind reports `6 bytes in 1 blocks are definitely lost`.
- **Correction:** "indirectly lost" means the only pointers to a block are inside **another leaked block**. Here `P1` was **freed**, not leaked, so no live or leaked block contains a pointer to `N1` → no pointer to `N1` exists anywhere → **definitely lost**.
