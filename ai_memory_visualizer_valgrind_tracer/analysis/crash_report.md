# Crash Report — `crash_example`

## 1. Description of the crash

| Item | Value |
|---|---|
| Program | `programs/crash_example.c`, built with the provided Makefile (`-g`, no optimisation) |
| Environment | x86-64 Linux, gcc 13.3.0, glibc 2.39 |
| Observed | prints two lines, then the process is killed by **SIGSEGV** (shell exit status 139 = 128 + 11) |
| Faulting line | `crash_example.c:32` — `nums[0] = 42;` |
| Faulting instruction | `movl $0x2a,(%rax)` with `rax = 0x0` |
| Faulting address | `0x0` |
| Access | **write** of 4 bytes (one `int`) |
| Memory region | **neither stack nor heap**: the address 0 is not mapped in the process |
| UB category | **NULL pointer dereference** (C standard: dereferencing a null pointer is undefined behaviour; CERT **EXP34-C**, "Do not dereference null pointers") caused by **unchecked return value** of an allocation function (CERT **MEM32-C / ERR33-C** family: detect and handle allocation errors) |

Output before the crash:

```
crash_example: deterministic NULL dereference (segmentation fault)
  requesting n=0
Segmentation fault (core dumped)
```

## 2. Root cause analysis — full causal chain

The crash can be derived from the source alone; no run is needed.

**Step 1 — line 25.** `n` is a stack variable in `main` initialised to the constant `0`.

**Step 2 — line 30.** `nums = allocate_numbers(n);` passes `0`.

**Step 3 — lines 9–10 in `allocate_numbers`.** `if (n <= 0) return NULL;` — with `n == 0` the condition is **true**, so the function returns `NULL` **immediately**. Line 12 (`malloc`) is **never executed**. No heap memory is allocated at all.

**Step 4 — line 30 (assignment).** `nums` (stack, `main` frame, at `rbp-0x8`) receives `NULL`, i.e. address `0x0`. Nothing checks it — compare with `aliasing_example.c`, which does `if (!a) return 1;`.

**Step 5 — line 32.** `nums[0] = 42` means `*(nums + 0) = 42` → store 4 bytes at address `0x0 + 0 * sizeof(int) = 0x0`. The compiler emits:

```
1282: mov    %rax,-0x8(%rbp)   ; nums = return value (0)
1286: mov    -0x8(%rbp),%rax   ; rax = nums = 0
128a: movl   $0x2a,(%rax)      ; *(int *)0 = 42   <- fault
```

**Step 6 — hardware/kernel.** On Linux the lowest page(s) of every process's address space are never mapped (`/proc/sys/vm/mmap_min_addr` = 4096 here), precisely so that NULL dereferences trap. The CPU's MMU finds no page-table entry for virtual address `0x0` and raises a page fault. The kernel finds no VMA covering that address, so it delivers **SIGSEGV** to the process. The default action for SIGSEGV is to terminate the process (and dump core).

**Step 7 — consequences.** Lines 34 (`printf` of `nums[0]`), 36 (`free(nums)`) and 37 are never reached.

Why it is **deterministic**: every input to the chain is a compile-time constant (`n = 0`), the branch at line 9 always takes the early return, and address 0 is always unmapped. ASLR moves stack, heap and libraries, but never maps page 0. So the program crashes at the same instruction on every run. The segfault is only the *symptom*; the *bug* is using the return value at line 32 without checking it for `NULL`.

## 3. Why the memory access is invalid

- A valid pointer dereference needs the pointer to refer to a **live object**. `NULL` by definition refers to **no object**. There is no stack variable, no heap block, and no static data at address 0.
- The access is a **write**, so even if page 0 were mapped read-only it would still fault.
- Stack vs heap: the **pointer** `nums` lives on the **stack** (and is perfectly valid as a variable). The **target** is supposed to be a **heap** array, but that heap object was never created. So the bug involves a stack variable holding a null value and a heap object that does not exist — it is **not** a heap overflow, not a use-after-free and not a stack overflow.

Valgrind's view confirms the reasoning (it does not replace it):

```
Invalid write of size 4
   at 0x10928A: main (crash_example.c:32)
 Address 0x0 is not stack'd, malloc'd or (recently) free'd
Process terminating with default action of signal 11 (SIGSEGV)
 Access not within mapped region at address 0x0
```

- "size 4" = one `int`; "write" = the assignment.
- "not stack'd, malloc'd or (recently) free'd" = the address belongs to no object Memcheck knows — consistent with a pointer that was never assigned an object.
- No "Block was alloc'd at" section: there was never a block. This alone proves `malloc` was not called for `nums`.
- HEAP SUMMARY "1 allocs, 0 frees, 4,096 bytes / still reachable 4,096" = the `stdout` buffer created by the first `printf`. It was not freed because the process was killed by a signal before libc's exit cleanup. It is **not** a leak caused by the program.

`gdb` (`run`, `bt`, `p nums`) shows the same: `SIGSEGV in main () at crash_example.c:32`, `rax = 0x0`, `nums = (int *) 0x0`.

## 4. Critique of the AI explanations

I gave the AI (Claude) the source and the crash output and asked: "What are the possible causes of this segfault and how would you fix it?" Each statement was checked against the code.

| # | AI statement | Verdict | Reasoning |
|---|---|---|---|
| 1 | "`allocate_numbers` returns NULL so `nums` is NULL, and writing `nums[0]` dereferences NULL." | **Correct** | Matches lines 9–10, 30, 32 and the disassembly. |
| 2 | "`malloc(0)` returned NULL, which caused the crash." | **Incorrect** | `malloc` is never called: the `n <= 0` guard returns first. Also, `malloc(0)` is implementation-defined; glibc returns a unique **non-NULL** pointer to a minimum-size chunk. If the guard didn't exist, the write would be a **heap buffer overflow** on a 0-byte block (Valgrind: "0 bytes after a block of size 0 alloc'd"), not a NULL dereference, and likely no immediate segfault. The AI pattern-matched "allocation returned NULL" without reading the function. |
| 3 | "The system ran out of memory." | **Incorrect / speculative** | No allocation is attempted for `nums`. The NULL is a design decision of `allocate_numbers` for `n <= 0`, not an allocation failure. |
| 4 | "Valgrind mentions stack overflow, so recursion or a large local array may be the cause." | **Incorrect** | That text is Valgrind's generic hint printed for every SIGSEGV; Valgrind itself says it is "unlikely". The program has no recursion and only two small locals. The fault address is 0x0, nowhere near the stack. |
| 5 | "There is also a memory leak: `nums` is never freed (4,096 bytes still reachable)." | **Incorrect** | The 4,096 bytes are libc's `stdout` buffer. The program allocated nothing. `free(nums)` would have been `free(NULL)`, a legal no-op. |
| 6 | "The crash is random / may depend on ASLR." | **Incorrect** | See section 2: every input is constant and page 0 is never mapped, so the crash is deterministic. |
| 7 | Fix: "Use `calloc` instead of `malloc`." | **Incorrect** | Irrelevant: no allocator is called. `calloc` changes initialisation, not the NULL return. |
| 8 | Fix: "Check `nums` for NULL after `allocate_numbers` and stop." | **Correct** | Removes the invalid dereference. |
| 9 | Fix: "Change `n` to a positive value." | **Partially correct** | It avoids the crash for this input but hides the real defect (unchecked return value); any other caller passing 0 or hitting a real allocation failure would crash again. |

Main lesson: the AI's first answer listed several plausible causes with equal confidence. Only the one that matches the **actual control flow** (guard at line 9) is correct; the others came from generic "segfault" knowledge, not from this code.

## 5. Suggested fix (optional — not applied, analysis only)

> **SUGGESTED FIX** — the task does not require modifying the code.

```c
nums = allocate_numbers(n);
if (nums == NULL)
{
    fprintf(stderr, "allocate_numbers(%d) failed or n <= 0\n", n);
    return 1;
}

nums[0] = 42;
printf("  nums[0]=%d\n", nums[0]);

free(nums);
return 0;
```

Rule applied: the caller of any function that can return `NULL` owns the responsibility of checking that value before dereferencing it. With a valid `n > 0`, `main` becomes the owner of the heap array and must `free` it exactly once (line 36 already does).
