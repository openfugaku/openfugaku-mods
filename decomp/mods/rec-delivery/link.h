#ifndef FM_REC_LINK_H
#define FM_REC_LINK_H

#define FM_REC_CHUNK (128u * 1024u)
enum FM_RecDecision { FM_REC_FAILED, FM_REC_WANT, FM_REC_STORED, FM_REC_MEASURED, FM_REC_STORED_REVIEW };

/* Stable values for Advisory.last_failure and the delivery worker's RAM counters. */
enum FM_RecFailure {
    FM_REC_OK = 0,
    FM_REC_WIFI_START = 1,
    FM_REC_WIFI_JOIN = 2,
    FM_REC_TCP = 3,
    FM_REC_ENTROPY = 4,
    FM_REC_HELLO = 5,
    FM_REC_PHONE_NONCE = 6,
    FM_REC_PROOF = 7,
    FM_REC_INVALID_TAG = 8,
    FM_REC_OFFER = 9,
    FM_REC_DECISION = 10,
    FM_REC_READ = 11,
    FM_REC_SEND = 12,
    FM_REC_FINAL = 13,
    FM_REC_STATUS = 14,
    FM_REC_PAUSE_TIMEOUT = 15,
    FM_REC_BUFFER = 16,
    FM_REC_PAIRING = 17,
    FM_REC_LIST = 18,
    FM_REC_METADATA = 19,
    FM_REC_PRIORITY = 20,
    FM_REC_POWER = 21,
};

struct FM_RecDiagnostics {
    volatile unsigned int retries, last_failure, wifi_joins, attempt;
};

/* Only the network worker uses this stream. The pairing is a 32-byte
 * secret and network-order IPv4 address (zero selects the DHCP gateway). */
enum FM_RecFailure FM_RecLink_offer(const unsigned char pairing[36], unsigned int gateway,
                                   unsigned char metadata[48], unsigned int queued,
                                   const struct FM_RecDiagnostics *diagnostics, int *decision);
enum FM_RecLocation { FM_REC_UNAVAILABLE, FM_REC_DISABLED, FM_REC_WAITING, FM_REC_FIX };
enum FM_RecFailure FM_RecLink_probe(const unsigned char pairing[36], unsigned gateway, unsigned record);
int FM_RecLink_ready(const unsigned char pairing[36], unsigned gateway);
enum FM_RecLocation FM_RecLink_receiveLocation(char coordinates[72]);
enum FM_RecFailure FM_RecLink_measure(const unsigned char pairing[36], unsigned gateway,
                                     const struct FM_RecDiagnostics *diagnostics, unsigned bytes);
enum FM_RecFailure FM_RecLink_sample(unsigned char *data, unsigned bytes, int last);
/* Reserve seven writable prefix bytes before the DMA range. */
enum FM_RecFailure FM_RecLink_send(unsigned char *data, unsigned int length, int last, unsigned int queued);
/* Copy the current offer's token. Returns 1 for a STORED_REVIEW receipt. */
int FM_RecLink_ticket(unsigned char token[16]);
/* Both sends return 1 on success, 0 on failure. */
int FM_RecLink_cleanupReady(void);
/* 1 for an authenticated command, 0 while idle, -1 to end cleanup.
 * Match both outputs against a stored photo before erasing it. */
int FM_RecLink_cleanupNext(unsigned char token[16], unsigned char digest[32]);
int FM_RecLink_erased(int success);
enum FM_RecFailure FM_RecLink_status(unsigned int queued, int paused);
void FM_RecLink_close(void);

#endif
