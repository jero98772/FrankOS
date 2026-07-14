#include "block.h"
#include "screen.h"

#define VIRTIO_MMIO_MAGIC       0x000
#define VIRTIO_MMIO_VERSION     0x004
#define VIRTIO_MMIO_DEVICE_ID   0x008
#define VIRTIO_MMIO_DRIVER_FEATURES  0x020
#define VIRTIO_MMIO_DRIVER_FEATURES_SEL 0x024
#define VIRTIO_MMIO_GUEST_PAGE_SIZE  0x028
#define VIRTIO_MMIO_QUEUE_SEL   0x030
#define VIRTIO_MMIO_QUEUE_NUM_MAX 0x034
#define VIRTIO_MMIO_QUEUE_NUM   0x038
#define VIRTIO_MMIO_QUEUE_ALIGN 0x03C
#define VIRTIO_MMIO_QUEUE_PFN   0x040
#define VIRTIO_MMIO_QUEUE_NOTIFY 0x050
#define VIRTIO_MMIO_STATUS      0x070

#define VIRTQ_DESC_F_NEXT  1
#define VIRTQ_DESC_F_WRITE 2

#define VIRTIO_STATUS_ACK       0x01
#define VIRTIO_STATUS_DRIVER    0x02
#define VIRTIO_STATUS_DRIVER_OK 0x04
#define VIRTIO_STATUS_FEATURES_OK 0x08

struct virtq_desc {
    u64 addr;
    u32 len;
    u16 flags;
    u16 next;
} __attribute__((packed));

#define VQ_SIZE 4

struct virtq_avail {
    u16 flags;
    u16 idx;
    u16 ring[VQ_SIZE];
} __attribute__((packed));

struct virtq_used_elem {
    u32 id;
    u32 len;
} __attribute__((packed));

struct virtq_used {
    u16 flags;
    u16 idx;
    struct virtq_used_elem ring[VQ_SIZE];
} __attribute__((packed));

struct blk_req_hdr {
    u32 type;
    u32 reserved;
    u64 sector;
} __attribute__((packed));

#define BLK_REQ_READ  0
#define BLK_REQ_WRITE 1

static volatile u8* mmio = 0;

#define VQ_ALIGN 4096
#define VQ_DESC_SIZE (VQ_SIZE * sizeof(struct virtq_desc))
#define VQ_AVAIL_SIZE (4 + VQ_SIZE * 2)
#define VQ_USED_OFFSET ((VQ_DESC_SIZE + VQ_AVAIL_SIZE + VQ_ALIGN - 1) & ~(VQ_ALIGN - 1))

static u8 vring_buf[8192] __attribute__((aligned(4096)));

static struct virtq_desc*   vq_desc = (struct virtq_desc*)(vring_buf + 0);
static struct virtq_avail*  vq_avail = (struct virtq_avail*)(vring_buf + VQ_DESC_SIZE);
static struct virtq_used*   vq_used  = (struct virtq_used*)(vring_buf + VQ_USED_OFFSET);

static struct blk_req_hdr req_hdr;
static u8 req_status;
static u8 req_data[BLOCK_SECTOR_SIZE] __attribute__((aligned(16)));

static void mmio_w(u32 off, u32 val) { *(volatile u32*)(mmio + off) = val; }
static void mem_fence() { asm volatile ("fence" ::: "memory"); }

static int probe_slot(int slot) {
    volatile u8* base = (volatile u8*)(0x10001000 + slot * 0x1000);
    u32 magic = *(volatile u32*)(base + VIRTIO_MMIO_MAGIC);
    if (magic != 0x74726976) return -1;
    u32 ver = *(volatile u32*)(base + VIRTIO_MMIO_VERSION);
    u32 did = *(volatile u32*)(base + VIRTIO_MMIO_DEVICE_ID);
    if (did == 0 && ver == 1) {
        *(volatile u32*)(base + VIRTIO_MMIO_STATUS) = VIRTIO_STATUS_ACK;
        mem_fence();
        did = *(volatile u32*)(base + VIRTIO_MMIO_DEVICE_ID);
    }
    if (did == 2) { mmio = base; return 0; }
    return -1;
}

int block_init() {
    for (int s = 0; s < 8; ++s) {
        if (probe_slot(s) == 0) goto init_device;
    }
    screen_puts("block: no device found\n");
    return -1;

init_device:
    for (u32 i = 0; i < sizeof(vring_buf); ++i) vring_buf[i] = 0;

    mmio_w(VIRTIO_MMIO_STATUS, VIRTIO_STATUS_ACK | VIRTIO_STATUS_DRIVER);
    mem_fence();

    u32 dev_features = *(volatile u32*)(mmio + 0x010);
    mmio_w(VIRTIO_MMIO_DRIVER_FEATURES, dev_features);
    mem_fence();

    mmio_w(VIRTIO_MMIO_STATUS, VIRTIO_STATUS_ACK | VIRTIO_STATUS_DRIVER
           | VIRTIO_STATUS_FEATURES_OK);
    mem_fence();

    mmio_w(VIRTIO_MMIO_QUEUE_SEL, 0);
    mem_fence();

    u32 max_q = *(volatile u32*)(mmio + VIRTIO_MMIO_QUEUE_NUM_MAX);
    if (max_q < VQ_SIZE) { screen_puts("block: queue too small\n"); return -1; }

    mmio_w(VIRTIO_MMIO_GUEST_PAGE_SIZE, 4096);
    mem_fence();
    mmio_w(VIRTIO_MMIO_QUEUE_ALIGN, VQ_ALIGN);
    mem_fence();
    mmio_w(VIRTIO_MMIO_QUEUE_PFN, (u32)vring_buf >> 12);
    mem_fence();
    mmio_w(VIRTIO_MMIO_QUEUE_NUM, VQ_SIZE);
    mem_fence();

    mmio_w(VIRTIO_MMIO_STATUS, VIRTIO_STATUS_ACK | VIRTIO_STATUS_DRIVER
           | VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK);
    mem_fence();

    return 0;
}

static int submit_request(u32 type, u32 lba) {
    u16 udone = vq_used->idx;
    u32 timeout = 10000000;

    req_hdr.type = type;
    req_hdr.reserved = 0;
    req_hdr.sector = lba;

    vq_desc[0].addr = (u64)(u32)&req_hdr;
    vq_desc[0].len = sizeof(struct blk_req_hdr);
    vq_desc[0].flags = VIRTQ_DESC_F_NEXT;
    vq_desc[0].next = 1;

    vq_desc[1].addr = (u64)(u32)req_data;
    vq_desc[1].len = BLOCK_SECTOR_SIZE;
    vq_desc[1].flags = ((type == BLK_REQ_READ) ? VIRTQ_DESC_F_WRITE : 0)
                       | VIRTQ_DESC_F_NEXT;
    vq_desc[1].next = 2;

    vq_desc[2].addr = (u64)(u32)&req_status;
    vq_desc[2].len = 1;
    vq_desc[2].flags = VIRTQ_DESC_F_WRITE;
    vq_desc[2].next = 0;

    mem_fence();

    u16 ai = vq_avail->idx;
    vq_avail->ring[ai % VQ_SIZE] = 0;
    mem_fence();
    vq_avail->idx = ai + 1;
    mem_fence();

    mmio_w(VIRTIO_MMIO_QUEUE_NOTIFY, 0);
    mem_fence();

    while (vq_used->idx == udone) {
        mem_fence();
        if (--timeout == 0) {
            screen_puts("virtio: timeout\n");
            return -1;
        }
    }

    mem_fence();
    if (req_status != 0) {
        screen_puts("virtio: device error\n");
        return -1;
    }
    return 0;
}

int block_read_sector(u32 lba, u8* buf) {
    if (submit_request(BLK_REQ_READ, lba) != 0) return -1;
    for (u32 i = 0; i < BLOCK_SECTOR_SIZE; ++i)
        buf[i] = req_data[i];
    return 0;
}

int block_write_sector(u32 lba, const u8* buf) {
    for (u32 i = 0; i < BLOCK_SECTOR_SIZE; ++i)
        req_data[i] = buf[i];
    return submit_request(BLK_REQ_WRITE, lba);
}
