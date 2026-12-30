int main(int argc, char **argv)
{
    struct x70_fatfs_block_device device = {
        &image, 0, 0, 0, image_read, image_write, image_sync
    };
    long bytes;
    size_t index;
    int result;
    if (argc != 3) {
        fprintf(stderr, "usage: %s SCENARIO IMAGE\n", argv[0]);
        return 2;
    }
    image.stream = fopen(argv[2], "r+b");
    if (!image.stream) {
        perror(argv[2]);
        return 2;
    }
    if (fseek(image.stream, 0, SEEK_END) || (bytes = ftell(image.stream)) < 0
            || bytes % 512) {
        fprintf(stderr, "image size is not a sector multiple\n");
        return 2;
    }
    image.sectors = (uint32_t)(bytes / 512);
    device.sector_count = image.sectors;
    result = x70_fatfs_mount(&file_system, &device);
    if (result) {
        fprintf(stderr, "cannot mount FatFs image: %d\n", result);
        fclose(image.stream);
        return 2;
    }
    x70_fatfs_store_init(&adapter, &file_system);
    file_ops = adapter.ops;
    file_ops.sync = checked_sync;
    default_store();
    for (index = 0; index < sizeof scenarios / sizeof scenarios[0]; ++index) {
        if (strcmp(scenarios[index].name, argv[1])) continue;
        scenarios[index].run();
        x70_fatfs_unmount(&file_system);
        fclose(image.stream);
        if (failures) {
            printf("FAIL %s (%d)\n", scenarios[index].name, failures);
            return 1;
        }
        printf("PASS %s\n", scenarios[index].name);
        return 0;
    }
    fprintf(stderr, "unknown scenario %s\n", argv[1]);
    x70_fatfs_unmount(&file_system);
    fclose(image.stream);
    return 2;
}
