/* Prepare ARM32 link fingerprints. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Decode ELF explicitly; macOS does not provide <elf.h>. */
enum {
    EHDR_SIZE = 52, SHDR_SIZE = 40, SYM_SIZE = 16, REL_SIZE = 8,
    ET_REL = 1, EM_ARM = 40, EF_ARM_EABI_VER5 = 0x05000000,
    SHT_NULL = 0, SHT_PROGBITS = 1, SHT_SYMTAB = 2, SHT_STRTAB = 3,
    SHT_RELA = 4, SHT_NOBITS = 8, SHT_REL = 9, SHT_SYMTAB_SHNDX = 18, SHT_RELR = 19,
    SHF_ALLOC = 2, SHF_EXECINSTR = 4, SHN_LORESERVE = 0xff00, SHN_XINDEX = 0xffff,
    MAX_OBJECT_SIZE = 64 * 1024 * 1024,
};

struct section {
    uint32_t name, type, flags, offset, size, link, info, entsize;
    bool code;
};

struct interval {
    size_t start, end;
};

struct marker {
    uint32_t section, offset;
    char kind;
};

static uint16_t u16(const unsigned char *p)
{
    return p[0] | (uint16_t)p[1] << 8;
}

static uint32_t u32(const unsigned char *p)
{
    return u16(p) | (uint32_t)u16(p + 2) << 16;
}

static bool within(size_t total, size_t offset, size_t width)
{
    return offset <= total && width <= total - offset;
}

static int compare_intervals(const void *left, const void *right)
{
    const struct interval *a = left, *b = right;
    return (a->start > b->start) - (a->start < b->start);
}

static int compare_markers(const void *left, const void *right)
{
    const struct marker *a = left, *b = right;
    if (a->section != b->section)
        return (a->section > b->section) - (a->section < b->section);
    return (a->offset > b->offset) - (a->offset < b->offset);
}

static bool string_table(const unsigned char *data, const struct section *section)
{
    return section->type == SHT_STRTAB && section->size &&
           data[section->offset] == 0 && data[section->offset + section->size - 1] == 0;
}

static bool read_sections(const unsigned char *data, size_t size, size_t table,
                          unsigned count, unsigned names, struct section *sections)
{
    /* No byte to be normalized can also belong to a header or another section. */
    struct interval *ranges = calloc(count + 1, sizeof *ranges);
    if (!ranges)
        return false;
    ranges[0] = (struct interval){0, EHDR_SIZE};
    ranges[1] = (struct interval){table, table + count * SHDR_SIZE};
    size_t range_count = 2;
    bool ok = false;
    for (unsigned i = 1; i < count; ++i) {
        const unsigned char *row = data + table + i * SHDR_SIZE;
        struct section *s = &sections[i];
        *s = (struct section){u32(row), u32(row + 4), u32(row + 8), u32(row + 16),
                              u32(row + 20), u32(row + 24), u32(row + 28), u32(row + 36), false};
        if (s->type == SHT_NULL || u32(row + 12) != 0)
            goto end;
        if (s->type == SHT_NOBITS)
            continue;
        if (!within(size, s->offset, s->size))
            goto end;
        if (s->size)
            ranges[range_count++] = (struct interval){s->offset, (size_t)s->offset + s->size};
    }
    qsort(ranges, range_count, sizeof *ranges, compare_intervals);
    for (size_t i = 1; i < range_count; ++i)
        if (ranges[i - 1].end > ranges[i].start)
            goto end;

    const struct section *str = &sections[names];
    if (!string_table(data, str))
        goto end;
    for (unsigned i = 1; i < count; ++i) {
        struct section *s = &sections[i];
        if (s->name >= str->size)
            goto end;
        const char *name = (const char *)data + str->offset + s->name;
        /* Do not normalize sections with merge, group, link-order or other flags. */
        s->code = s->type == SHT_PROGBITS && s->flags == (SHF_ALLOC | SHF_EXECINSTR) &&
                  (!strcmp(name, ".text") || !strncmp(name, ".text.", 6));
    }
    ok = true;
end:
    free(ranges);
    return ok;
}

static bool normalize_code(const unsigned char *data, unsigned char *out,
                           const struct section *sections, unsigned count, unsigned symtab)
{
    const struct section *sym = &sections[symtab];
    const struct section *str = &sections[sym->link];
    size_t symbol_count = sym->size / SYM_SIZE, marker_count = 0;
    struct marker *markers = calloc(symbol_count, sizeof *markers);
    if (!markers)
        return false;
    bool ok = false;
    for (size_t i = 0; i < symbol_count; ++i) {
        const unsigned char *row = data + sym->offset + i * SYM_SIZE;
        uint32_t name = u32(row), value = u32(row + 4);
        uint16_t index = u16(row + 14);
        if (name >= str->size || index == SHN_XINDEX || (index >= count && index < SHN_LORESERVE))
            goto end;
        if (index >= count || !sections[index].code)
            continue;
        const char *s = (const char *)data + str->offset + name;
        if (s[0] != '$' || !s[1] || (s[2] && s[2] != '.'))
            continue;
        /* ARM ELF mapping symbols delimit ARM instructions, Thumb instructions,
         * and embedded data such as literal pools. Preserve the last two. */
        if (s[1] != 'a' && s[1] != 'd' && s[1] != 't')
            continue;
        if (row[12] != 0 || u32(row + 8) || value > sections[index].size || (s[1] == 'a' && value % 4))
            goto end;
        markers[marker_count++] = (struct marker){index, value, s[1]};
    }
    qsort(markers, marker_count, sizeof *markers, compare_markers);
    for (size_t i = 0; i < marker_count; ++i) {
        const struct marker *m = &markers[i];
        const struct section *s = &sections[m->section];
        uint32_t limit = s->size;
        if (i + 1 < marker_count && markers[i + 1].section == m->section) {
            limit = markers[i + 1].offset;
            if (limit == m->offset && markers[i + 1].kind != m->kind)
                goto end;
        }
        if (m->kind == 'a') {
            size_t bytes = limit - m->offset;
            memset(out + s->offset + m->offset, 0, bytes - bytes % 4);
        }
    }
    ok = true;
end:
    free(markers);
    return ok;
}

/* Bytes of code a REL relocation's addend and instruction bits occupy; 0 for unsupported types. */
static unsigned relocation_width(unsigned type)
{
    switch (type) {
    case 1:  /* R_ARM_PC24 */
    case 2:  /* R_ARM_ABS32 */
    case 3:  /* R_ARM_REL32 */
    case 10: /* R_ARM_THM_CALL */
    case 28: /* R_ARM_CALL */
    case 29: /* R_ARM_JUMP24 */
    case 30: /* R_ARM_THM_JUMP24 */
    case 38: /* R_ARM_TARGET1 */
    case 40: /* R_ARM_V4BX */
    case 41: /* R_ARM_TARGET2 */
    case 42: /* R_ARM_PREL31 */
    case 43: /* R_ARM_MOVW_ABS_NC */
    case 44: /* R_ARM_MOVT_ABS */
    case 45: /* R_ARM_MOVW_PREL_NC */
    case 46: /* R_ARM_MOVT_PREL */
    case 47: /* R_ARM_THM_MOVW_ABS_NC */
    case 48: /* R_ARM_THM_MOVT_ABS */
    case 49: /* R_ARM_THM_MOVW_PREL_NC */
    case 50: /* R_ARM_THM_MOVT_PREL */
    case 51: /* R_ARM_THM_JUMP19 */
        return 4;
    case 102: /* R_ARM_THM_JUMP11 */
    case 103: /* R_ARM_THM_JUMP8 */
        return 2;
    default:
        return 0;
    }
}

static bool restore_relocations(const unsigned char *data, unsigned char *out,
                                const struct section *sections, unsigned count, unsigned symtab)
{
    size_t symbol_count = sections[symtab].size / SYM_SIZE;
    for (unsigned i = 1; i < count; ++i) {
        const struct section *rel = &sections[i];
        if (rel->type == SHT_RELA || rel->type == SHT_RELR || rel->type == SHT_SYMTAB_SHNDX)
            return false;
        if (rel->type != SHT_REL)
            continue;
        if (rel->entsize != REL_SIZE || rel->size % REL_SIZE || rel->link != symtab ||
            !rel->info || rel->info >= count)
            return false;
        const struct section *target = &sections[rel->info];
        for (size_t j = 0; j < rel->size; j += REL_SIZE) {
            const unsigned char *row = data + rel->offset + j;
            uint32_t offset = u32(row), info = u32(row + 4);
            if ((info >> 8) >= symbol_count || !within(target->size, offset, 1))
                return false;
            if (!target->code)
                continue;
            /* GNU REL addends and instruction bits are in the input bytes,
             * not the relocation table. Preserve every affected instruction byte. */
            unsigned width = relocation_width(info & 0xff);
            if (!width || !within(target->size, offset, width))
                return false;
            size_t word = (size_t)target->offset + offset;
            memcpy(out + word, data + word, width);
        }
    }
    return true;
}

static struct section *read_arm_sections(const unsigned char *data, size_t size,
                                         unsigned *count, unsigned *names)
{
    static const unsigned char magic[] = {0x7f, 'E', 'L', 'F', 1, 1, 1};
    if (size < EHDR_SIZE || memcmp(data, magic, sizeof magic) || u16(data + 16) != ET_REL ||
        u16(data + 18) != EM_ARM || u32(data + 20) != 1 || u32(data + 24) || u32(data + 28) ||
        u32(data + 36) != EF_ARM_EABI_VER5 || u16(data + 40) != EHDR_SIZE ||
        u16(data + 42) || u16(data + 44) || u16(data + 46) != SHDR_SIZE)
        return NULL; /* Only little-endian ARM EABI5 ET_REL without program headers. */
    *count = u16(data + 48);
    *names = u16(data + 50);
    size_t table = u32(data + 32);
    static const unsigned char null_section[SHDR_SIZE] = {0};
    if (*count < 2 || *count >= SHN_LORESERVE || !*names || *names >= *count ||
        table < EHDR_SIZE || !within(size, table, *count * SHDR_SIZE) ||
        memcmp(data + table, null_section, sizeof null_section))
        return NULL;

    struct section *sections = calloc(*count, sizeof *sections);
    if (sections && !read_sections(data, size, table, *count, *names, sections)) {
        free(sections);
        return NULL;
    }
    return sections;
}

static bool normalize(const unsigned char *data, unsigned char *out, size_t size)
{
    unsigned count, names;
    struct section *sections = read_arm_sections(data, size, &count, &names);
    if (!sections)
        return false;
    bool ok = false;
    unsigned symtab = 0;
    for (unsigned i = 1; i < count; ++i) {
        const struct section *s = &sections[i];
        if (s->type != SHT_SYMTAB)
            continue;
        if (symtab || s->entsize != SYM_SIZE || s->size < SYM_SIZE || s->size % SYM_SIZE ||
            s->info > s->size / SYM_SIZE || s->link >= count || !string_table(data, &sections[s->link]))
            goto end;
        symtab = i;
    }
    if (!symtab)
        goto end;
    memcpy(out, data, size);
    ok = normalize_code(data, out, sections, count, symtab) &&
         restore_relocations(data, out, sections, count, symtab);
end:
    free(sections);
    return ok;
}

static unsigned char *read_object(FILE *file, size_t *size)
{
    if (fseek(file, 0, SEEK_END))
        return NULL;
    long length = ftell(file);
    if (length < EHDR_SIZE || length > MAX_OBJECT_SIZE || fseek(file, 0, SEEK_SET))
        return NULL;
    *size = (size_t)length;
    unsigned char *input = malloc(*size);
    if (input && fread(input, 1, *size, file) == *size && fgetc(file) == EOF && !ferror(file))
        return input;
    free(input);
    return NULL;
}

static bool write_shape(FILE *file)
{
    size_t size = 0;
    unsigned char *input = read_object(file, &size);
    unsigned char *output = input ? malloc(size) : NULL;
    bool ok = output && normalize(input, output, size) &&
              fwrite(output, 1, size, stdout) == size && !fflush(stdout);
    free(input);
    free(output);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s OBJECT\n", argv[0]);
        return EXIT_FAILURE;
    }
    const char *path = argv[1];
    FILE *file = fopen(path, "rb");
    if (!file) {
        perror(path);
        return EXIT_FAILURE;
    }
    bool ok = write_shape(file);
    fclose(file);
    if (!ok)
        fprintf(stderr, "ARM32 shape: %s: unsupported or unreadable ARM relocatable object\n", path);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
