# C - Singly linked lists

Functions to build and use a singly linked list of `list_t` nodes (see `lists.h`).

| File | Function | Description |
|---|---|---|
| `lists.h` | — | `list_t` structure and all prototypes |
| `0-print_list.c` | `size_t print_list(const list_t *h);` | Prints every element, `[0] (nil)` if `str` is NULL; returns number of nodes |
| `1-list_len.c` | `size_t list_len(const list_t *h);` | Returns the number of elements |
| `2-add_node.c` | `list_t *add_node(list_t **head, const char *str);` | Adds a new node at the beginning |
| `3-add_node_end.c` | `list_t *add_node_end(list_t **head, const char *str);` | Adds a new node at the end |
| `4-free_list.c` | `void free_list(list_t *head);` | Frees the whole list |

Compiled with: `gcc -Wall -Werror -Wextra -pedantic -std=gnu89`
