struct storage_context { struct { unsigned int file_count; } directory_state; };
extern struct { struct storage_context *context; } storage_file_context_slot;
