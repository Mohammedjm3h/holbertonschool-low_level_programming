# AI Memory Visualizer + Valgrind Tracer

Analysis of small C programs that intentionally misuse memory (stack lifetimes, heap ownership, aliasing, use-after-free, NULL dereference), using step-by-step memory maps, Valgrind, and critical review of AI explanations.

| File | Task | Content |
|---|---|---|
| `analysis/memory_maps.md` | 0. AI Memory Visualizer | Stack frames of `stack_example.c` (recursion, frame reuse), heap + aliasing in `aliasing_example.c`, ownership in `heap_example.c`, AI errors corrected |
| `analysis/valgrind_analysis.md` | 1. Valgrind & AI Memory Tracer | Each Valgrind report classified and mapped to the exact memory object and lifetime violation, AI errors corrected |
| `analysis/crash_report.md` | 2. AI Assisted Crash Report | Deterministic NULL-dereference crash: causal chain, UB category, critique of AI causes/fixes, optional fix |

Environment: x86-64 Linux, gcc 13.3.0, glibc 2.39, Valgrind 3.22.0.
Build flags: `-Wall -Wextra -Werror -pedantic -std=gnu89 -g`.
