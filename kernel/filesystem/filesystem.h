// =============================================================================
// filesystem.h — Simple In-Memory Filesystem Interface
// =============================================================================
// This filesystem is entirely in RAM — no disk access.  It is designed to
// demonstrate the key abstractions of a VFS (Virtual Filesystem):
//   - Files with names, data, and metadata
//   - Directories that contain entries
//   - Standard operations: open, read, write, mkdir, list
// =============================================================================
#pragma once
#include "kernel.h"

// Initialise the filesystem with a root directory and some example files.
void filesystem_init();

// Read up to `size` bytes from the file at `path` into `buf`.
// Returns the number of bytes read, or -1 if the file does not exist.
int fs_read(const char* path, char* buf, u32 size);

// Write `size` bytes from `buf` to the file at `path`, creating it if needed.
// Returns the number of bytes written, or -1 on error.
int fs_write(const char* path, const char* buf, u32 size);

// Create a directory at `path`.
// Returns 0 on success, -1 on error.
int fs_mkdir(const char* path);

// List the contents of directory `path` to the screen.
void fs_list(const char* path);

// Change the current working directory.
// Returns 0 on success, -1 if the path does not exist or is not a directory.
int fs_setcwd(const char* path);
