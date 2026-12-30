/* Original AArch64 scalar loop, retained as the row equivalence reference. */
void halation_extract_row_scalar(const unsigned int *row, unsigned int *sum_e,
    unsigned int *sum_b, unsigned int cells, unsigned int words, const unsigned int *table)
{
    unsigned int x, i;
    for (x = 0; x < cells; ++x) {
        unsigned int sum = 0;
        for (i = 0; i < words; ++i) {
            unsigned int pixel = *row++;
            unsigned int cb = (pixel >> 16) & 255, cr = pixel >> 24;
            unsigned int a = cb > 128 ? cb - 128 : 128 - cb;
            unsigned int b = cr > 128 ? cr - 128 : 128 - cr;
            unsigned int weight = 256 - 2 * (a > b ? a : b);
            unsigned int v0 = table[pixel & 255], v1 = table[(pixel >> 8) & 255];
            if (weight < 64) weight = 64;
            sum += (((v0 >> 16) * weight) >> 8) << 16 | (v0 & 65535);
            sum += (((v1 >> 16) * weight) >> 8) << 16 | (v1 & 65535);
        }
        sum_e[x] += sum >> 16;
        sum_b[x] += sum & 65535;
    }
}
