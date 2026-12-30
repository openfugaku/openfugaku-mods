/* The pack and image layouts (../DESIGN.md, "Pack format");
 * decomp/tools/mod_extension.py writes them. Little-endian words. */
#ifndef FM_EXTENSION_FORMAT_H
#define FM_EXTENSION_FORMAT_H

#define FM_EXTENSION_PACK_MAGIC 0x50584d46u    /* "FMXP" */
#define FM_EXTENSION_IMAGE_MAGIC 0x45584d46u   /* "FMXE" */
#define FM_EXTENSION_SAFE_MAGIC  0x55504d46u   /* "FMPU": User-mode safe image */
#define FM_EXTENSION_VERSION 1u
#define FM_EXTENSION_IMAGE_VERSION 2u
#define FM_EXTENSION_HEADER_BYTES 64u

struct FM_ExtensionPackHeader {
    unsigned int magic, version;
    unsigned int resident_crc, resident_bytes;  /* CRC32 of the resident code and read-only data */
    unsigned int count, directory_crc;
    unsigned int reserved[2];
};

struct FM_ExtensionEntry {
    unsigned int offset, size, crc;             /* size 0: absent */
};

/* At the image's load base; offsets are from the base. The file holds
 * loaded bytes (this header, code and data) and then the relocation list:
 * for each of relocation_count words to add (base + header - link_base) to,
 * the distance in words from the one before (the first: from the header's
 * end), seven bits a byte, low bits first, zero-filled to a whole word. */
struct FM_ExtensionImageHeader {
    unsigned int magic, version, identifier;
    unsigned int loaded, zeroed, relocation_count;
    unsigned int link_base;
    unsigned int exports, init, fini;           /* 0: none (exports is required) */
    unsigned int alignment;
    unsigned int reserved[5];
};

#endif
