/* RAM storage transport for a statically placed SD-boot image.
 * All addresses and ABI selection come from located facts in the generated
 * binding unit. No controller MMIO, firmware caller recognition or host callbacks.
 */
typedef unsigned int u32;
typedef int s32;
struct ram_storage_config {
    u32 firmware, firmware_size, firmware_capacity;
    u32 managed, managed_size;
    u32 bad_blocks_slot, bad_blocks_buffer;
    u32 loader_block_bytes, app_block_shift;
    u32 app_state, indexed_limit, source_aperture, handle_slots, page_bytes;
    u32 default_base, default_limit, default_count, default_workspace;
};
extern const struct ram_storage_config ram_storage_config;
struct ram_storage_log {
    u32 loader_reads, firmware_reads, managed_reads, managed_writes, erases;
    u32 bytes_read, bytes_written, errors, last_offset, last_length;
};
volatile struct ram_storage_log ram_storage_log;
/* These are linear RAM volumes, not a NAND FTL. A handle selects the
   request's declared physical range; logical blocks map one-to-one. */
struct ram_map { u32 base, count, valid; };
static struct ram_map maps[16];
struct stock_map {
    u32 base, limit, count;
    unsigned short cursor, used, entries[];
};
static void copy(unsigned char *out, const unsigned char *in, u32 size) {
    while (size && (((u32)out | (u32)in) & 3)) { *out++ = *in++; --size; }
    while (size >= 4) { *(u32 *)out = *(const u32 *)in; out += 4; in += 4; size -= 4; }
    while (size--) *out++ = *in++;
}
static void fill(unsigned char *out, unsigned char value, u32 size) {
    u32 word = (u32)value * 0x01010101u;
    while (size && ((u32)out & 3)) { *out++ = value; --size; }
    while (size >= 4) { *(u32 *)out = word; out += 4; size -= 4; }
    while (size--) *out++ = value;
}
static s32 error(void) { ram_storage_log.errors++; return -30; }
static s32 firmware_read(u32 offset, u32 size, u32 output) {
    u32 present;
    if (offset > ram_storage_config.firmware_capacity || size > ram_storage_config.firmware_capacity - offset)
        return error();
    ram_storage_log.last_offset = offset; ram_storage_log.last_length = size;
    present = offset < ram_storage_config.firmware_size ? ram_storage_config.firmware_size - offset : 0;
    if (present > size) present = size;
    copy((unsigned char *)output, (const unsigned char *)(ram_storage_config.firmware + offset), present);
    fill((unsigned char *)(output + present), 255, size - present);
    ram_storage_log.bytes_read += size;
    return 0;
}
s32 ram_loader_initialize(void) {
    *(volatile u32 *)ram_storage_config.bad_blocks_slot = ram_storage_config.bad_blocks_buffer;
    *(volatile u32 *)ram_storage_config.bad_blocks_buffer = 0;
    return 0;
}
s32 ram_ready(void) { return 0; }
s32 ram_loader_read(u32 offset,u32 output,u32 blocks,u32 flags) {
    u32 unit=ram_storage_config.loader_block_bytes;
    ram_storage_log.loader_reads++;
    if (!unit || (unit & (unit-1)) || blocks > (ram_storage_config.firmware_capacity >> __builtin_ctz(unit))) return error();
    return firmware_read(offset & ~(unit-1), blocks * unit, output);
}
s32 ram_build_map(u32 pointer) {
    const u32 *request=(const u32 *)pointer;
    u32 base=request[0], limit=request[1], count=request[2], slot=request[6], i;
    struct stock_map *map=(struct stock_map *)request[3];
    unsigned char *bitmap=(unsigned char *)&map->entries[count];
    u32 capacity=ram_storage_config.managed_size>> ram_storage_config.app_block_shift;
    if (slot>=16 || request[4]>1 || base>capacity || limit>capacity-base || count>limit)
        return error();
    map->base=base; map->limit=limit; map->count=count;
    map->cursor=count<limit ? count : 65535; map->used=0;
    for (i=0;i<count;i++) map->entries[i]=i;
    fill(bitmap,0,(limit+7)>>3);
    for (i=count;i<limit;i++) bitmap[i>>3]|=1u<<(i&7);
    maps[slot].base=base; maps[slot].count=count; maps[slot].valid=1;
    if (ram_storage_config.handle_slots)
        ((volatile u32 *)ram_storage_config.handle_slots)[slot]=request[3];
    return 0;
}
s32 ram_begin_request(u32 pointer) {
    if (*(const u32 *)pointer>1) return error();
    return 0;
}
s32 ram_app_initialize(void) {
    u32 request[7]; s32 status;
    request[0]=ram_storage_config.default_base;
    request[1]=ram_storage_config.default_limit;
    request[2]=ram_storage_config.default_count;
    request[3]=ram_storage_config.default_workspace;
    request[4]=0; request[5]=0; request[6]=0;
    status=ram_build_map((u32)request);
    if (status) return status;
    /* The argument bound is not the block-map allocation size. Indexed
       reads bypass that map, so preserve every neighboring stock field. */
    *(volatile u32 *)ram_storage_config.app_state = 1;
    return 0;
}
s32 ram_indexed_read(u32 block,u32 blocks,u32 output,u32 progress,u32 selector) {
    u32 offset, size, complete; s32 status;
    ram_storage_log.firmware_reads++;
    if (block > ram_storage_config.firmware_capacity >> ram_storage_config.app_block_shift || blocks > ram_storage_config.firmware_capacity >> ram_storage_config.app_block_shift)
        return error();
    if (block >= ram_storage_config.indexed_limit) return error();
    offset=block << ram_storage_config.app_block_shift;
    size=blocks << ram_storage_config.app_block_shift;
    status=firmware_read(offset,size,output);
    if (status==0 && progress) for (complete=1;complete<=blocks;complete++)
        ((void (*)(u32))progress)(complete << ram_storage_config.app_block_shift);
    return status;
}
static s32 managed_range(u32 slot,u32 block,u32 within,u32 size,u32 *offset) {
    u32 bytes;
    if (slot>=16 || !maps[slot].valid) return error();
    if (ram_storage_config.handle_slots && !((volatile u32 *)ram_storage_config.handle_slots)[slot]) return error();
    bytes=maps[slot].count<< ram_storage_config.app_block_shift;
    if (block>maps[slot].count) return error();
    *offset=block<< ram_storage_config.app_block_shift;
    if (within>bytes-*offset) return error();
    *offset+=within;
    if (size>bytes-*offset) return error();
    *offset+=maps[slot].base<< ram_storage_config.app_block_shift;
    return 0;
}
static s32 mapped_read(u32 slot,u32 block,u32 within,u32 size,u32 output) {
    u32 offset; if (managed_range(slot,block,within,size,&offset)) return -30;
    ram_storage_log.managed_reads++; ram_storage_log.bytes_read+=size;
    copy((unsigned char *)output,(const unsigned char *)(ram_storage_config.managed+offset),size); return 0;
}
static s32 mapped_write(u32 slot,u32 block,u32 within,u32 size,u32 input) {
    u32 offset; if (managed_range(slot,block,within,size,&offset)) return -30;
    ram_storage_log.managed_writes++; ram_storage_log.bytes_written+=size;
    copy((unsigned char *)(ram_storage_config.managed+offset),(const unsigned char *)input,size); return 0;
}
s32 ram_managed_read(u32 block,u32 within,u32 size,u32 output) {
    return mapped_read(0,block,within,size,output);
}
s32 ram_managed_write(u32 block,u32 within,u32 size,u32 input) {
    return mapped_write(0,block,within,size,input);
}
s32 ram_read_blocks(u32 block,u32 blocks,u32 output) {
    if (blocks > ram_storage_config.managed_size >> ram_storage_config.app_block_shift) return error();
    return ram_managed_read(block,0,blocks << ram_storage_config.app_block_shift,output);
}
s32 ram_write_blocks(u32 block,u32 blocks,u32 input) {
    if (blocks > ram_storage_config.managed_size >> ram_storage_config.app_block_shift) return error();
    return ram_managed_write(block,0,blocks << ram_storage_config.app_block_shift,input);
}
static s32 mapped_erase(u32 slot,u32 block,u32 blocks) {
    u32 offset,size;
    if (blocks > ram_storage_config.managed_size >> ram_storage_config.app_block_shift) return error();
    size=blocks << ram_storage_config.app_block_shift;
    if (managed_range(slot,block,0,size,&offset)) return -30;
    ram_storage_log.erases++; fill((unsigned char *)(ram_storage_config.managed+offset),255,size); return 0;
}
s32 ram_erase_blocks(u32 block,u32 blocks) { return mapped_erase(0,block,blocks); }

s32 ram_request_read(u32 pointer) {
    const u32 *request=(const u32 *)pointer;
    if (request[4]>1) return error();
    return mapped_read(request[6],request[0],request[1],request[2],request[3]);
}
s32 ram_request_write(u32 pointer) {
    const u32 *request=(const u32 *)pointer;
    if (request[4]>1 || request[5]>1) return error();
    return mapped_write(request[7],request[0],request[1],request[2],request[3]);
}
s32 ram_request_read_blocks(u32 pointer) {
    const u32 *r=(const u32 *)pointer;
    if (r[3]>1 || r[1]>ram_storage_config.managed_size>> ram_storage_config.app_block_shift) return error();
    return mapped_read(r[5],r[0],0,r[1]<< ram_storage_config.app_block_shift,r[2]);
}
s32 ram_request_write_blocks(u32 pointer) {
    const u32 *r=(const u32 *)pointer;
    if (r[3]>1 || r[4]>1 || r[1]>ram_storage_config.managed_size>> ram_storage_config.app_block_shift) return error();
    return mapped_write(r[6],r[0],0,r[1]<< ram_storage_config.app_block_shift,r[2]);
}
s32 ram_request_erase_blocks(u32 pointer) {
    const u32 *r=(const u32 *)pointer;
    if (r[2]>1) return error();
    return mapped_erase(r[4],r[0],r[1]);
}
static s32 page_request(u32 pointer,u32 writing) {
    const u32 *r=(const u32 *)pointer;
    u32 page=ram_storage_config.page_bytes;
    unsigned long long offset=(unsigned long long)r[0]*page, size=(unsigned long long)r[1]*page;
    if (!page || offset>ram_storage_config.managed_size || size>ram_storage_config.managed_size)
        return error();
    if (writing) return mapped_write(r[3],0,(u32)offset,(u32)size,r[2]);
    return mapped_read(r[3],0,(u32)offset,(u32)size,r[2]);
}
s32 ram_request_read_pages(u32 pointer) { return page_request(pointer,0); }
s32 ram_request_write_pages(u32 pointer) { return page_request(pointer,1); }
/* Byte-counted loader transport: the source is an address in the stock
   flash aperture; the actual bytes are copied from the card RAM backing. */
s32 ram_flash_copy(u32 output,u32 source,u32 bytes,u32 flags) {
    ram_storage_log.loader_reads++;
    if (source < ram_storage_config.source_aperture) return error();
    return firmware_read(source-ram_storage_config.source_aperture,bytes,output);
}
