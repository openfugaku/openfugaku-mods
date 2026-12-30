#ifndef FM_CACHES_LINES_H
#define FM_CACHES_LINES_H
/* X-Processor Pro and X-Processor 4 (Cortex-A7 MPCore, 64-byte lines): a range off whole lines is maintained as the lines that hold it,
 * with its partial edge lines cleaned before an invalidate, and recorded in
 * FM_Caches_rounded (fm_caches.h). The cores are coherent with each other;
 * this body refuses too once its call sites are audited against its line
 * size (ledger.md, X25). */
#define FM_CACHES_PARTIAL_LINES FM_CACHES_PARTIAL_ENCLOSED
#endif
