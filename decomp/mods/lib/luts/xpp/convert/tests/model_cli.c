#include "fm_lut_convert_model.h"
#include "fm_lut_live_companion.h"
#include "x70_checksum.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const struct FM_LutConvertTables fm_extension_exports;

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    FILE *source = fopen(argv[1], "rb");
    void *workspace = malloc(FM_LutConvertModel_size());
    if (!source || !workspace)
        return 2;
    memset(workspace, 0xab, FM_LutConvertModel_size());
    struct FM_LutConvertModel *model = FM_LutConvertModel_begin(workspace, &fm_extension_exports,
                                                               (unsigned)atoi(argv[2]), "LOOK");
    enum FM_LutConvertResult result;
    char data[FM_LUT_MODEL_READ_BYTES];
    for (;;) {
        result = FM_LutConvertModel_step(model);
        if (result == FM_LUT_CONVERT_READ) {
            if (fseek(source, FM_LutConvertModel_readOffset(model), SEEK_SET))
                return 2;
            unsigned bytes = (unsigned)fread(data, 1, sizeof data, source);
            if (ferror(source))
                return 2;
            FM_LutConvertModel_feed(model, data, bytes, feof(source));
        } else if (result != FM_LUT_CONVERT_WORK) {
            break;
        }
    }
    fprintf(stderr, "workspace %zu result %d\n", FM_LutConvertModel_size(), result);
    if (result != FM_LUT_CONVERT_DONE)
        return 1;
    for (unsigned base = 0; base < 2; ++base) {
        struct FM_LutConvertFiles output = FM_LutConvertModel_files(model, base);
        printf("%u %u %u %.8f %.8f\n", output.recipe_bytes, output.companion_bytes,
               output.candidate, output.p95, output.p99);
        fwrite(output.recipe, 1, output.recipe_bytes, stdout);
        if (output.companion_bytes) {
            fwrite(output.companion_header, 1, FM_LUT_MODEL_HEADER_BYTES, stdout);
            fwrite(output.companion_nodes, 1, output.companion_bytes - FM_LUT_MODEL_HEADER_BYTES, stdout);
        }
        struct FM_LutLiveCompanion live;
        memcpy(&live, output.live_header, FM_LUT_MODEL_LIVE_HEADER_BYTES);
        memcpy(live.nodes, output.live_nodes, sizeof live.nodes);
        if (!FM_LutLiveCompanion_valid(&live, sizeof live, x70_crc32(output.recipe, output.recipe_bytes)))
            return 3;
        fwrite(&live, 1, sizeof live, stdout);
    }
    fclose(source);
    free(workspace);
    return 0;
}
