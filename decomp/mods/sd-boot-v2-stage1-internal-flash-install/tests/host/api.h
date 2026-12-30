/* The stock routines the installer and lib/nand-backup's blocks.c call. */
int nand_driver_initialized(void);
int nand_initialize_driver(int *request);
void nand_shutdown_driver(void);
unsigned int nand_get_block_count(void);
unsigned int nand_get_pages_per_block(void);
unsigned int nand_get_page_size(void);
int nand_read_physical_blocks_with_spare_request(unsigned int *request);
int nand_read_four_registers(unsigned int page, unsigned int *output, int interrupt_wait, int timeout);
int nand_classify_spare_markers(const unsigned int *spare);
void nand_lock_driver(void);
void nand_unlock_driver(void);
int nand_erase_repeated(unsigned int address, int wait, int timeout);
void nand_write_vector_words(const unsigned int *words);
int nand_write_block_pages(unsigned int block, unsigned char *data, int a, int b, int c);
int nand_verify_physical_pages(unsigned int page, const unsigned char *expected, unsigned int count,
                               int spare, int ecc, int flags);
