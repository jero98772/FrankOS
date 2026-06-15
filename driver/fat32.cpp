#include "fat32.h"
#include "block.h"
#include "screen.h"

static FAT32Info fs;
static u8 sector_buf[BLOCK_SECTOR_SIZE];

static int rdsec(u32 lba) { return block_read_sector(lba, sector_buf); }
static int wrsec(u32 lba) { return block_write_sector(lba, sector_buf); }

static u32 clus2lba(u32 c) { return fs.data_lba + (c - 2) * fs.sectors_per_cluster; }

static u32 get_fat(u32 c) {
    u32 off = c * 4, sect = fs.fat_lba + (off / fs.bytes_per_sector);
    if (rdsec(sect)) return FAT32_EOF;
    return *(u32*)(sector_buf + (off % fs.bytes_per_sector)) & 0x0FFFFFFF;
}

static int set_fat(u32 c, u32 v) {
    u32 off = c * 4, sect = fs.fat_lba + (off / fs.bytes_per_sector);
    if (rdsec(sect)) return -1;
    u32* p = (u32*)(sector_buf + (off % fs.bytes_per_sector));
    *p = (*p & 0xF0000000) | (v & 0x0FFFFFFF);
    if (wrsec(sect)) return -1;
    // mirror
    u32 ms = fs.fat_lba + fs.sectors_per_fat + (off / fs.bytes_per_sector);
    if (rdsec(ms)) return -1;
    u32* mp = (u32*)(sector_buf + (off % fs.bytes_per_sector));
    *mp = (*mp & 0xF0000000) | (v & 0x0FFFFFFF);
    return wrsec(ms);
}

static u32 alloc_cluster() {
    u32 n = (fs.total_sectors - (fs.data_lba - fs.partition_lba)) / fs.sectors_per_cluster;
    for (u32 c = 2; c < n + 2; ++c)
        if (get_fat(c) == 0) return c;
    return 0;
}

static int free_chain(u32 c) {
    while (c >= 2 && c < FAT32_EOF) { u32 n = get_fat(c); set_fat(c, 0); c = n; }
    return 0;
}

struct DirEntry {
    u8  name[11]; u8 attr; u8 nt_res; u8 crt_tt;
    u16 crt_t, crt_d, lst_d;
    u16 clus_hi, wrt_t, wrt_d, clus_lo;
    u32 size;
} __attribute__((packed));

static void to83(const char* name, u8 out[11]) {
    for (int i = 0; i < 11; ++i) out[i] = ' ';
    int ni = 0, ei = 0;
    char nb[9]={}, eb[4]={};
    const char* dot = 0;
    for (const char* p = name; *p; ++p) if (*p == '.') { dot = p; break; }
    if (!dot) { while (name[ni] && ni < 8) { nb[ni] = name[ni]; ++ni; } }
    else {
        while (&name[ni] < dot && ni < 8) { nb[ni] = name[ni]; ++ni; }
        while (dot[ei+1] && ei < 3) { eb[ei] = dot[ei+1]; ++ei; }
    }
    for (int i = 0; i < ni; ++i) out[i] = (nb[i] >= 'a' && nb[i] <= 'z') ? nb[i]-32 : nb[i];
    for (int i = 0; i < ei; ++i) out[8+i] = (eb[i] >= 'a' && eb[i] <= 'z') ? eb[i]-32 : eb[i];
}

// Resolve dir_cluster == 0 → root_cluster
static u32 resolve(u32 dc) { return dc == 0 ? fs.root_cluster : dc; }

// Walk the cluster chain of directory `dc`, finding entry named `name`.
// Returns sector LBA + byte offset of the matching entry.
// If `free_slot` is set, find a free slot instead.
static int find_in_dir(u32 dc, const char* name, u32* out_lba, u32* out_off, bool free_slot) {
    u8 name83[11];
    if (!free_slot) to83(name, name83);
    u32 c = resolve(dc);
    while (c >= 2 && c < FAT32_EOF) {
        u32 base = clus2lba(c);
        for (u32 s = 0; s < fs.sectors_per_cluster; ++s) {
            if (block_read_sector(base + s, sector_buf)) return -1;
            for (u32 i = 0; i < fs.bytes_per_sector; i += 32) {
                DirEntry* e = (DirEntry*)(sector_buf + i);
                if (!free_slot) {
                    if (e->name[0] == 0) return -1;
                    if (e->name[0] == 0xE5) continue;
                    if (e->attr == 0x0F) continue;
                    bool ok = true;
                    for (int j = 0; j < 11; ++j)
                        if (e->name[j] != name83[j]) { ok = false; break; }
                    if (ok) { *out_lba = base + s; *out_off = i; return 0; }
                } else {
                    if (e->name[0] == 0 || e->name[0] == 0xE5) {
                        *out_lba = base + s; *out_off = i; return 0;
                    }
                }
            }
        }
        c = get_fat(c);
    }
    return -1;
}

static int read_chain(u32 start, u8* buf, u32 max, u32* out) {
    u32 c = start, pos = 0;
    while (c >= 2 && c < FAT32_EOF && pos < max) {
        u32 base = clus2lba(c);
        for (u32 s = 0; s < fs.sectors_per_cluster && pos < max; ++s) {
            if (block_read_sector(base + s, sector_buf)) return -1;
            u32 chunk = fs.bytes_per_sector;
            if (pos + chunk > max) chunk = max - pos;
            for (u32 j = 0; j < chunk; ++j) buf[pos + j] = sector_buf[j];
            pos += chunk;
        }
        c = get_fat(c);
    }
    *out = pos;
    return 0;
}

// ─── Public API ───────────────────────────────────────────────────────────
static bool vbr_valid() {
    return *(u16*)(sector_buf + 0x1FE) == 0xAA55 &&
           *(u16*)(sector_buf + 0x0B) >= 512 &&
           sector_buf[0x0D] > 0;
}

int fat32_mount() {
    if (block_read_sector(0, sector_buf)) { screen_puts("fat32: MBR read failed\n"); return -1; }
    u8* pt = sector_buf + 0x1BE;
    u32 plba = *(u32*)(pt + 8), psect = *(u32*)(pt + 12);
    bool have_part = (psect != 0);
    if (have_part) {
        if (block_read_sector(plba, sector_buf)) { screen_puts("fat32: VBR read failed\n"); return -1; }
    }
    // If no partition table, sector 0 IS the VBR (superfloppy)
    if (!have_part && vbr_valid()) {
        plba = 0;
    }
    if (plba == 0 && !have_part && !vbr_valid()) {
        screen_puts("fat32: no valid BPB\n");
        return -1;
    }
    fs.partition_lba = plba;
    fs.bytes_per_sector = *(u16*)(sector_buf + 0x0B);
    fs.sectors_per_cluster = sector_buf[0x0D];
    fs.reserved_sectors = *(u16*)(sector_buf + 0x0E);
    fs.fat_count = sector_buf[0x10];
    fs.sectors_per_fat = *(u32*)(sector_buf + 0x24);
    fs.root_cluster = *(u32*)(sector_buf + 0x2C);
    fs.total_sectors = *(u32*)(sector_buf + 0x20);
    fs.fat_lba = plba + fs.reserved_sectors;
    fs.data_lba = fs.fat_lba + fs.fat_count * fs.sectors_per_fat;
    fs.mounted = true;

    screen_puts("fat32: mount OK, spc=");
    { char b[12]; int i=0; u32 v=fs.sectors_per_cluster; if(v==0){b[i++]='0';}else{char t[12];int ti=0;while(v>0){b[i++]='0'+(v%10);v/=10;}while(ti>0)b[--i]=t[ti];} b[i]=0; screen_puts(b); }
    screen_puts(" root_cluster=");
    { char b[12]; int i=0; u32 v=fs.root_cluster; if(v==0){b[i++]='0';}else{char t[12];int ti=0;while(v>0){b[i++]='0'+(v%10);v/=10;}while(ti>0)b[--i]=t[ti];} b[i]=0; screen_puts(b); }
    screen_putc('\n');
    return 0;
}

int fat32_read_file(u32 dc, const char* name, u8* buf, u32* out_sz) {
    u32 lba, off;
    if (find_in_dir(dc, name, &lba, &off, false)) return -1;
    if (block_read_sector(lba, sector_buf)) return -1;
    DirEntry* e = (DirEntry*)(sector_buf + off);
    u32 cluster = ((u32)e->clus_hi << 16) | e->clus_lo;
    u32 sz = e->size;
    if (cluster == 0) { *out_sz = 0; return 0; }
    return read_chain(cluster, buf, sz, out_sz);
}

int fat32_write_file(u32 dc, const char* name, const u8* buf, u32 size) {
    // If exists, free old clusters
    u32 lba, off;
    if (find_in_dir(dc, name, &lba, &off, false) == 0) {
        if (block_read_sector(lba, sector_buf)) return -1;
        DirEntry* e = (DirEntry*)(sector_buf + off);
        u32 old = ((u32)e->clus_hi << 16) | e->clus_lo;
        if (old) free_chain(old);
    }

    u32 cs = fs.sectors_per_cluster * fs.bytes_per_sector;
    u32 need = (size + cs - 1) / cs;
    if (need == 0) need = 1;

    // Allocate chain
    u32 first = 0, prev = 0;
    for (u32 i = 0; i < need; ++i) {
        u32 c = alloc_cluster();
        if (c == 0) return -1;
        set_fat(c, FAT32_EOF);
        if (prev) set_fat(prev, c); else first = c;
        prev = c;
    }

    // Write data
    u32 pos = 0, c = first;
    while (c >= 2 && c < FAT32_EOF && pos < size) {
        u32 base = clus2lba(c);
        for (u32 s = 0; s < fs.sectors_per_cluster && pos < size; ++s) {
            u32 rem = size - pos;
            u32 chunk = rem < fs.bytes_per_sector ? rem : fs.bytes_per_sector;
            for (u32 j = 0; j < chunk; ++j) sector_buf[j] = buf[pos + j];
            for (u32 j = chunk; j < fs.bytes_per_sector; ++j) sector_buf[j] = 0;
            if (block_write_sector(base + s, sector_buf)) return -1;
            pos += chunk;
        }
        c = get_fat(c);
    }

    // Write directory entry (find free slot)
    if (find_in_dir(dc, name, &lba, &off, true)) return -1;
    u8 name83[11]; to83(name, name83);
    DirEntry e;
    for (int i = 0; i < 11; ++i) e.name[i] = name83[i];
    e.attr = 0x20; e.nt_res = 0; e.crt_tt = 0;
    e.crt_t = 0; e.crt_d = 0; e.lst_d = 0;
    e.clus_hi = (u16)(first >> 16);
    e.wrt_t = 0; e.wrt_d = 0;
    e.clus_lo = (u16)(first & 0xFFFF);
    e.size = size;

    if (block_read_sector(lba, sector_buf)) return -1;
    for (u32 j = 0; j < sizeof(DirEntry); ++j) ((u8*)(sector_buf + off))[j] = ((u8*)&e)[j];
    return block_write_sector(lba, sector_buf);
}

void fat32_list(u32 dc) {
    screen_puts("Type  Name\n"); screen_puts("----  ----\n");
    u32 c = resolve(dc);
    while (c >= 2 && c < FAT32_EOF) {
        u32 base = clus2lba(c);
        for (u32 s = 0; s < fs.sectors_per_cluster; ++s) {
            if (block_read_sector(base + s, sector_buf)) return;
            for (u32 i = 0; i < fs.bytes_per_sector; i += 32) {
                DirEntry* e = (DirEntry*)(sector_buf + i);
                if (e->name[0] == 0) return;
                if (e->name[0] == 0xE5) continue;
                if (e->attr == 0x0F) continue;
                char pn[14]; int pi = 0;
                for (int j = 0; j < 8 && e->name[j] != ' '; ++j)
                    pn[pi++] = (e->name[j]>='A'&&e->name[j]<='Z') ? e->name[j]+32 : e->name[j];
                if (e->name[8] != ' ') {
                    pn[pi++] = '.';
                    for (int j = 8; j < 11 && e->name[j] != ' '; ++j)
                        pn[pi++] = (e->name[j]>='A'&&e->name[j]<='Z') ? e->name[j]+32 : e->name[j];
                }
                pn[pi] = 0;
                if (e->attr & 0x10) screen_puts("dir   ");
                else screen_puts("file  ");
                screen_puts(pn);
                if (!(e->attr & 0x10)) {
                    screen_puts("  (");
                    u32 sz = e->size; char sb[12]; int si=0;
                    if (sz==0)sb[si++]='0'; else{char t[12];int ti=0;while(sz>0){t[ti++]='0'+(sz%10);sz/=10;}while(ti>0)sb[si++]=t[--ti];}
                    sb[si]=0; screen_puts(sb); screen_puts(" bytes)");
                }
                screen_putc('\n');
            }
        }
        c = get_fat(c);
    }
}

int fat32_find_entry(u32 dc, const char* name, u32* out_cluster, u8* out_attr) {
    u32 lba, off;
    if (find_in_dir(dc, name, &lba, &off, false)) return -1;
    if (block_read_sector(lba, sector_buf)) return -1;
    DirEntry* e = (DirEntry*)(sector_buf + off);
    if (out_cluster) *out_cluster = ((u32)e->clus_hi << 16) | e->clus_lo;
    if (out_attr) *out_attr = e->attr;
    return 0;
}

int fat32_mkdir(u32 dc, const char* name) {
    if (find_in_dir(dc, name, 0, 0, false) == 0) return -1;
    u32 c = alloc_cluster(); if (c == 0) return -1;
    set_fat(c, FAT32_EOF);
    // Zero out cluster
    u32 base = clus2lba(c);
    for (u32 j = 0; j < fs.bytes_per_sector; ++j) sector_buf[j] = 0;
    for (u32 s = 0; s < fs.sectors_per_cluster; ++s)
        if (block_write_sector(base + s, sector_buf)) return -1;

    u32 lba, off;
    if (find_in_dir(dc, name, &lba, &off, true)) return -1;
    u8 name83[11]; to83(name, name83);
    DirEntry e;
    for (int i = 0; i < 11; ++i) e.name[i] = name83[i];
    e.attr = 0x10; e.nt_res = 0; e.crt_tt = 0;
    e.crt_t = 0; e.crt_d = 0; e.lst_d = 0;
    e.clus_hi = (u16)(c >> 16); e.wrt_t = 0; e.wrt_d = 0;
    e.clus_lo = (u16)(c & 0xFFFF); e.size = 0;
    if (block_read_sector(lba, sector_buf)) return -1;
    for (u32 j = 0; j < sizeof(DirEntry); ++j) ((u8*)(sector_buf + off))[j] = ((u8*)&e)[j];
    return block_write_sector(lba, sector_buf);
}

int fat32_delete(u32 dc, const char* name) {
    u32 lba, off;
    if (find_in_dir(dc, name, &lba, &off, false)) return -1;
    if (block_read_sector(lba, sector_buf)) return -1;
    DirEntry* e = (DirEntry*)(sector_buf + off);
    u32 cluster = ((u32)e->clus_hi << 16) | e->clus_lo;
    if (cluster) free_chain(cluster);
    e->name[0] = 0xE5;
    return block_write_sector(lba, sector_buf);
}

int fat32_read_dir(u32 dc, fat32_dir_callback cb, void* user) {
    if (!cb) return -1;
    u32 c = resolve(dc);
    while (c >= 2 && c < FAT32_EOF) {
        u32 base = clus2lba(c);
        for (u32 s = 0; s < fs.sectors_per_cluster; ++s) {
            if (block_read_sector(base + s, sector_buf)) return -1;
            for (u32 i = 0; i < fs.bytes_per_sector; i += 32) {
                DirEntry* de = (DirEntry*)(sector_buf + i);
                if (de->name[0] == 0) return 0;
                if (de->name[0] == 0xE5) continue;
                if (de->attr == 0x0F) continue;

                FAT32DirEntry e;
                int pi = 0;
                for (int j = 0; j < 8 && de->name[j] != ' '; ++j)
                    e.name[pi++] = (de->name[j]>='A'&&de->name[j]<='Z') ? de->name[j]+32 : de->name[j];
                if (de->name[8] != ' ') {
                    e.name[pi++] = '.';
                    for (int j = 8; j < 11 && de->name[j] != ' '; ++j)
                        e.name[pi++] = (de->name[j]>='A'&&de->name[j]<='Z') ? de->name[j]+32 : de->name[j];
                }
                e.name[pi] = 0;
                e.attr    = de->attr;
                e.size    = de->size;
                e.cluster = ((u32)de->clus_hi << 16) | de->clus_lo;

                int r = cb(&e, user);
                if (r != 0) return r;
            }
        }
        c = get_fat(c);
    }
    return 0;
}
