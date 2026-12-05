# C - Variadic functions

Functions that take a variable number of arguments, using the `stdarg.h`
macros `va_start`, `va_arg` and `va_end`.

| File | Description |
| ---- | ----------- |
| `variadic_functions.h` | Header with all prototypes (include guarded) |
| `0-sum_them_all.c` | Returns the sum of all its parameters |
| `1-print_numbers.c` | Prints numbers separated by a separator, then a new line |
| `2-print_strings.c` | Prints strings separated by a separator (`(nil)` for NULL), then a new line |
| `3-print_all.c` | Prints anything according to a format (`c`, `i`, `f`, `s`) |

Compiled with: `gcc -Wall -Werror -Wextra -pedantic -std=gnu89`
