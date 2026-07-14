# kernel/filesystem — Filesystem Abstraction (FAT32)

Filesystem abstraction layer backed by FAT32 on VirtIO block device.

## Key Functions
- `filesystem_init()` — init block driver, mount FAT32, set cwd
- `fs_read(path, buf, size)` — read file contents
- `fs_write(path, buf, size)` — write/overwrite file
- `fs_mkdir(path)` — create directory
- `fs_list(path)` — list directory contents to screen
- `fs_setcwd(path)` — change current working directory

## Implementation Notes
- All paths are absolute (start with `/`) or relative to cwd
- Delegates to `fat32_*` functions in drivers/

## Dependencies
- drivers: block (VirtIO), fat32, screen
