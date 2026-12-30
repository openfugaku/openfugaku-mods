/* The check emits the event itself. */
#define FM_EVENT(...)
#define FM_ON(event, function) void emit_##event(const struct event *value) { function(value); }
