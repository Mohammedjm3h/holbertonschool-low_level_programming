# Valgrind Analysis — From Diagnostic to Memory Misuse

Programs: `heap_example.c` and `aliasing_example.c` (mandatory). `stack_example.c` and `crash_example.c` were also run for completeness.

## Command used

```bash
valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes ./<program>
```

- `--leak-check=full` gives the allocation stack for each leaked block.
- `--show-leak-kinds=all` also shows "still reachable" blocks (to identify them, not to ignore them).
- `--track-origins=yes` would show where any uninitialised value came from.

Environment: Valgrind 3.22.0, gcc 13.3.0, glibc 2.39, x86-64. Programs built with `-g` (line numbers in traces). `aliasing_example` was built without `-Werror` because gcc 13 refuses to compile it (`-Werror=use-after-free`, see `memory_maps.md`).

## Summary

| Program | Valgrind finding | Classification | Line | Memory object |
|---|---|---|---|---|
| heap_example | 6 bytes definitely lost | Memory leak — **leak due to lost ownership** | alloc at 21 (via 51); lost at 69 | `alice->name` (`"Alice\0"`, 6 B) |
| aliasing_example | Invalid read of size 4 | **Use-after-free (read)** | 42 | `H1` + 8 (`b[2]`) |
| aliasing_example | Invalid write of size 4 | **Use-after-free (write)** | 44 | `H1` + 12 (`b[3]`) |
| aliasing_example | Invalid read of size 4 | **Use-after-free (read)** | 45 | `H1` + 12 (`b[3]`) |
| crash_example | Invalid write of size 4, address 0x0, SIGSEGV | **NULL pointer dereference** | 32 | none (no object at 0x0) — see `crash_report.md` |
| stack_example | 0 errors | — | — | — |
| all | uninitialised value use | **none reported** | — | — |

No use of uninitialised memory was reported in any program. In `stack_example`, `local_buf[2..15]` are uninitialised, but they are never read, so there is nothing for Memcheck to report (Memcheck reports uses that affect behaviour, not the mere existence of uninitialised bytes).

---

## 1. `heap_example` — leak due to lost ownership

### Raw output (relevant part)

```
HEAP SUMMARY:
    in use at exit: 6 bytes in 1 blocks
  total heap usage: 5 allocs, 4 frees, 4,138 bytes allocated

6 bytes in 1 blocks are definitely lost in loss record 1 of 1
   at 0x4846828: malloc (vgpreload_memcheck-amd64-linux.so)
   by 0x109211: person_new (heap_example.c:21)
   by 0x1092FA: main (heap_example.c:51)

LEAK SUMMARY:
   definitely lost: 6 bytes in 1 blocks
   indirectly lost: 0 bytes in 0 blocks
```

### Accounting for every allocation

| # | Size | Where | Object | Freed? |
|---|---|---|---|---|
| 1 | 4096 | inside the first `printf` | `stdout` buffer (libc) | yes, by libc at exit |
| 2 | 16 | line 14 (call at 51) | `P1` = `Person` alice | yes, line 69 → 41 |
| 3 | 6 | line 21 (call at 51) | `N1` = `"Alice\0"` | **no** |
| 4 | 16 | line 14 (call at 52) | `P2` = `Person` bob | yes, line 67 |
| 5 | 4 | line 21 (call at 52) | `N2` = `"Bob\0"` | yes, line 66 |

4096 + 16 + 6 + 16 + 4 = **4,138 bytes**, 5 allocs, 4 frees — matches Valgrind exactly. The 6-byte leaked block is `len + 1` for `"Alice"` (5 + 1).

### Error type

Memory leak, category **definitely lost**: at exit no pointer to the block exists anywhere (not in registers, stack, globals, or any other heap block).

### Memory object involved

`N1`, the 6-byte heap copy of `"Alice"` allocated at `heap_example.c:21` in the call `person_new("Alice", 30)` from line 51.

### Lifetime violation / cause

Ownership chain: `main` → `alice` → `P1` → `P1->name` → `N1`. The **only** reference to `N1` is the field `P1->name`, stored inside `P1`.

At line 69, `person_free_partial(alice)` executes only `free(p)` (line 41). This ends the lifetime of `P1`. The field `name` is part of `P1`, so the only pointer to `N1` disappears with it. `N1` stays allocated but is now unreachable — nobody can ever free it. This is a leak **caused by freeing the owner before releasing what it owns**.

Compare with bob (lines 66–67): `free(bob->name)` first, then `free(bob)`. Correct child-before-parent order → no leak. The function name `person_free_partial` describes the bug: it frees only half of the object graph.

Why the trace points to line 21/51 and not 69: Valgrind cannot know where you *should* have freed. It reports **where the lost block was born**. The programmer must trace forward from that allocation to find the point where the last reference was lost (line 69 → 41).

Secondary latent leak (not triggered in this run): on the error path (lines 54–60), `person_free_partial` would also leak the `name` of whichever `Person` succeeded.

---

## 2. `aliasing_example` — use-after-free through an alias

### Raw output (first error in full, others summarised)

```
Invalid read of size 4
   at 0x1092F5: main (aliasing_example.c:42)
 Address 0x4a7f088 is 8 bytes inside a block of size 20 free'd
   at 0x484988F: free (vgpreload_memcheck-amd64-linux.so)
   by 0x1092D1: main (aliasing_example.c:38)
 Block was alloc'd at
   at 0x4846828: malloc (vgpreload_memcheck-amd64-linux.so)
   by 0x1091E4: make_numbers (aliasing_example.c:12)
   by 0x109272: main (aliasing_example.c:30)

Invalid write of size 4  at main (aliasing_example.c:44)
 Address 0x4a7f08c is 12 bytes inside a block of size 20 free'd   (same free/alloc stacks)

Invalid read of size 4   at main (aliasing_example.c:45)
 Address 0x4a7f08c is 12 bytes inside a block of size 20 free'd   (same free/alloc stacks)

HEAP SUMMARY: in use at exit: 0 bytes in 0 blocks
  total heap usage: 2 allocs, 2 frees, 4,116 bytes allocated
ERROR SUMMARY: 3 errors from 3 contexts
```

### Decoding each part of the message

| Part | Meaning |
|---|---|
| `Invalid read of size 4` | The CPU loaded 4 bytes = one `int`. |
| `at main (aliasing_example.c:42)` | The instruction that performed the access. |
| `Address 0x4a7f088 is 8 bytes inside a block of size 20` | Block base is `0x4a7f080`; offset 8 = index 2 (`8 / sizeof(int)`). Size 20 = `5 * sizeof(int)`. |
| `free'd at … line 38` | The block's lifetime ended at `free(a)`. |
| `alloc'd at make_numbers line 12, called from line 30` | It is the array created by `make_numbers(5)`. |

The same block appears in all three errors (offsets 8 and 12 = `b[2]`, `b[3]`).

### Memory object involved

`H1`: the 20-byte `int[5]` allocated in `make_numbers` (line 12), returned to `main` and stored in `a` (line 30), then aliased by `b` (line 34).

### Lifetime violation / cause

1. Line 34, `b = a;` copies the address, **not** the array. `a` and `b` are two names for one object.
2. Line 38, `free(a)` ends the lifetime of `H1`. Since `b` refers to the same object, `b` becomes dangling **at the same moment** as `a`. Freeing "through `a`" does not leave a valid copy behind in `b`.
3. Lines 42, 44, 45 access `H1` through `b`:
   - line 42: **use-after-free read** of `b[2]`
   - line 44: **use-after-free write** of `b[3]` — the most dangerous, because it modifies memory that now belongs to the allocator (glibc stores its tcache `next`/`key` metadata in bytes 0–15 of a freed chunk) or to whatever object `malloc` hands it to next.
   - line 45: **use-after-free read** of `b[3]`.

Terminology: this is a **use-after-free via a dangling alias**. It is not a leak (the block was freed exactly once) and not a double free.

### Why Valgrind can say "free'd"

Memcheck replaces `malloc`/`free`, marks freed blocks as inaccessible, and keeps them in a **freed-blocks queue** (default 20 MB) instead of handing them back immediately. Because the block is still in that queue, Memcheck remembers its alloc and free stacks and can say "inside a block of size 20 free'd". If the block had already left the queue and been reused, the same bug could appear as a valid access to a different object, or as a vague "not stack'd, malloc'd or (recently) free'd" — that's why "(recently)" appears in that message.

### Why the program "works" anyway

Native run: line 42 printed `502389549` (garbage = part of glibc's tcache key), line 45 printed `1234`, exit status 0. Under Valgrind line 42 printed `22`, because Memcheck's `free` does not overwrite the block. Neither result is "correct"; the behaviour is undefined and the visible value depends on the allocator. The absence of a crash proves nothing.

### Note: what Valgrind does **not** report

Line 40 prints `(void *)b` after the free. Valgrind is silent because the pointer **variable** `b` (on the stack) is valid; only the **memory it points to** is invalid. Memcheck checks accesses to memory, not whether a pointer value is "stale". gcc's `-Wuse-after-free` (default level 2) also ignores line 40 and only flags the dereferences at 42, 44, 45.

---

## 3. Other programs (for completeness)

- **stack_example**: `ERROR SUMMARY: 0 errors`. `1 allocs, 1 frees, 4,096 bytes` = only the `stdout` buffer. All objects are stack objects with correct lifetimes; `p_local` never escapes `dump_frame`.
- **crash_example**: `Invalid write of size 4 at main (crash_example.c:32) — Address 0x0 is not stack'd, malloc'd or (recently) free'd`, then `SIGSEGV`. The "still reachable: 4,096 bytes" is the `stdout` buffer, still in use because the process was killed by a signal before libc could release it — not a leak by the program. Full analysis in `crash_report.md`.

---

## AI review — where the AI interpretation was wrong

I gave the AI (Claude) each raw Valgrind output and asked "explain each error and its cause". Its answers were used as hypotheses only.

### Mistake 1 — wrong leak category (heap_example)

- **AI said:** "`alice->name` is *indirectly lost* because it was only reachable through the `alice` struct."
- **Why wrong:** Valgrind clearly says `definitely lost: 6 bytes`, `indirectly lost: 0`. "Indirectly lost" requires the parent block to be **leaked** (still allocated but unreachable), so the child is only lost "because of" the parent. Here the parent `P1` was **freed**. A freed block is not scanned for pointers, so `N1` has no pointer to it at all → definitely lost.
- **Fix to my reasoning:** leak categories describe the **pointer graph at exit**, not the original ownership structure.

### Mistake 2 — wrong line blamed (heap_example)

- **AI said:** "The bug is at line 21: the `malloc` for `p->name` is not freed."
- **Why incomplete:** line 21 is correct code; it is only where the leaked block was **allocated**. The defect is in `person_free_partial` (line 41) called at line 69, where the parent is freed without first freeing `p->name`. Valgrind's leak stack is an allocation stack, never a "missing free" location.

### Mistake 3 — wrong allocation count (heap_example)

- **AI said:** "5 allocs / 4 frees means one of the program's 5 `malloc` calls is leaked."
- **Why wrong:** the program performs only **4** `malloc` calls (2 × `Person`, 2 × name). The 5th allocation (4096 bytes) is the `stdout` buffer allocated by the first `printf`. The numbers only work out as 4096 + 16 + 6 + 16 + 4 = 4138. Without this, a reader cannot reconcile "4,138 bytes" with a 6-byte leak.

### Mistake 4 — "only `b` is invalid; the use-after-free proves aliasing broke" (aliasing_example)

- **AI said:** "`a` was freed correctly; `b` is the dangling pointer because it was not updated."
- **Why misleading:** there is nothing to "update". `a` and `b` are equal; both refer to the freed block and both are dangling after line 38. Using `a[2]` at line 42 instead of `b[2]` would produce exactly the same Valgrind error. The bug is accessing an object after its lifetime ended, regardless of which alias is used.

### Mistake 5 — confusing "crash-free" with "safe" (aliasing_example)

- **AI said:** "Since the program exits with status 0 and the write succeeded, the memory was still usable."
- **Why wrong:** the native run printed garbage for `b[2]` (allocator metadata), and the write at line 44 corrupted glibc's tcache key. It did not crash only because no later allocation of that size inspected the chunk. Undefined behaviour does not have to crash.
