/* The stock names metadata.c uses, for the host check. */
#ifndef STILL_RECORD_TEST_API_H
#define STILL_RECORD_TEST_API_H
struct stage_state { int value; };
struct capture_metadata { int value; };
struct capture_common_metadata { unsigned int words[2]; };
struct capture_tag_payload { int value; };
void capture_build_metadata_blocks(struct stage_state *stage, struct capture_metadata *primary, int auxiliary,
                                   struct capture_common_metadata *common, struct capture_metadata *vendor,
                                   struct capture_tag_payload *tags, int option);
#endif
