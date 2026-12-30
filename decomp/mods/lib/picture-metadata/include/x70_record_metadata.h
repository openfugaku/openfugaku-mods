#ifndef X70_RECORD_METADATA_H
#define X70_RECORD_METADATA_H
struct stage_state;
struct capture_metadata;
struct capture_common_metadata;
struct capture_tag_payload;
struct x70_record_metadata {
    struct stage_state *stage;
    struct capture_metadata *primary;
    int auxiliary;
    struct capture_common_metadata *common;
    struct capture_metadata *vendor;
    struct capture_tag_payload *tags;
    int option;
};
/* Registered X70_SHARED storage and callback live for the region's lifetime. Observers
 * run synchronously after stock builds the metadata, in registration order.
 * They may edit their fields but cannot retain the stack-owned event. */
struct x70_record_metadata_observer {
    struct x70_record_metadata_observer *next;
    void (*completed)(const struct x70_record_metadata *event);
};
int x70_record_metadata_observe(struct x70_record_metadata_observer *observer);
#endif
