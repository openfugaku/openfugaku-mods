void nand_shutdown_driver(void);
int nand_driver_initialized(void);
int nand_initialize_driver(int *request);
int nand_read_physical_blocks_with_spare_request(unsigned int *request);
unsigned int nand_get_block_count(void);
unsigned int nand_get_pages_per_block(void);
unsigned int nand_get_page_size(void);
