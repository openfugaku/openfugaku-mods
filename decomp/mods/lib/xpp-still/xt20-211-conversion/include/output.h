/* RAW CONVERSION save output request of the editor (X-T20 2.11).
 *
 * The stock converter records the JPEG output of the selected picture in its
 * record: +0x822 is the IMAGE SIZE index (L=0, M=1, S=2 at 3:2 aspect +0x426)
 * and +0x42d is the quality config (FINE=1, NORMAL=0). The API request uses
 * size 0=L,1=M,2=S and quality 0=FINE,1=NORMAL; (0,0) leaves stock's L/FINE. */
#ifndef FM_XT20_CONVERSION_OUTPUT_H
#define FM_XT20_CONVERSION_OUTPUT_H

struct FM_Xt20RawOutputFields {
    unsigned int size_index;
    unsigned int quality_code;
};

/* 1 and the stock record values for a non-neutral valid request; 0 for the
 * neutral (0,0) request and for values outside the API's range. */
static inline int FM_Xt20Raw_outputFields(unsigned int size, unsigned int quality,
                                          struct FM_Xt20RawOutputFields *fields)
{
    if (!fields || size > 2u || quality > 1u) return 0;
    if (!size && !quality) return 0;
    fields->size_index = size;
    fields->quality_code = quality == 0u ? 1u : 0u;
    return 1;
}

/* API target half: set (or neutral-clear) the next saved JPEG's output. */
void FM_Xt20Raw_setOutput(unsigned int size, unsigned int quality);

/* 1 and the stock record values while a non-neutral request is set. */
int FM_Xt20Raw_outputRequest(unsigned int *size_index, unsigned int *quality_code);

#endif
