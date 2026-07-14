# Networks Skill

Networking concepts relevant to operating systems (not yet implemented in FrankOS).

## OS Networking Layers
- **Socket API**: user-space interface (socket, bind, listen, accept, connect, send, recv)
- **TCP/UDP**: transport layer protocol handling
- **IP**: routing, fragmentation, reassembly
- **Ethernet/ARP**: link layer, address resolution
- **Network Driver**: NIC hardware abstraction

## Key Data Structures
- Socket descriptor table (per-process or global)
- Network buffer (sk_buff / mbuf) — packet with header/data/tail room
- ARP cache — IP-to-MAC mapping (hash table)
- Routing table — destination/netmask → gateway/interface

## VirtIO-Net (QEMU)
- VirtIO MMIO transport at `0x10001000` + per-slot offset
- Device ID 1 (network card)
- Uses virtqueues for transmit/receive
- Would follow same init pattern as `drivers/block.cpp` (VirtIO block)

## Future Integration Points
- New driver: `drivers/net.cpp`
- New kernel module: `kernel/network/`
- Add network initialization to `kernel_main()` in `kernel/core/`
