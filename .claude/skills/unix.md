# Unix Skill

Unix philosophy and patterns reflected in FrankOS.

## Unix Core Concepts
- **Everything is a file** — devices, pipes, sockets all accessed via file descriptors
- **Small, focused tools** — each program does one thing well
- **Process isolation** — separate address spaces via MMU
- **Shell as a process** — the shell is just another user-space process

## FrankOS Inspirations
- Shell prompt (`myos>`) modeled after Unix shells
- `ls`, `cat`, `mkdir`, `cd`, `ps`, `kill` — Unix-inspired command names
- Background process output management (terminal discipline)
- The scheduler's `nice` command is a direct Unix concept

## Unix vs FrankOS Differences
- No `fork`/`exec` — processes are created with a function pointer
- No `pipe` or IPC yet
- No file descriptors — filesystem operations are direct function calls
- No user/kernel space split — everything runs in M-mode
- Single-tasking for the shell (processes run in background only)
