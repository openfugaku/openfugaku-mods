struct host {
    int fail_sync;
};

struct image {
    FILE *stream;
    uint32_t sectors;
};

static struct host host;
static struct image image;
static struct x70_fatfs file_system;
static struct x70_fatfs_store adapter;
static struct x70_ota_file_ops file_ops;

static int image_read(void *context, uint32_t lba, uint32_t sectors, void *data)
{
    struct image *source = context;
    if (lba > source->sectors || sectors > source->sectors - lba) return -1;
    if (fseeko(source->stream, (off_t)lba * 512, SEEK_SET)) return -1;
    return fread(data, 512, sectors, source->stream) == sectors ? 0 : -1;
}

static int image_write(void *context, uint32_t lba, uint32_t sectors,
                       const void *data)
{
    struct image *target = context;
    if (lba > target->sectors || sectors > target->sectors - lba) return -1;
    if (fseeko(target->stream, (off_t)lba * 512, SEEK_SET)) return -1;
    return fwrite(data, 512, sectors, target->stream) == sectors ? 0 : -1;
}

static int image_sync(void *context)
{
    struct image *target = context;
    return fflush(target->stream) || fsync(fileno(target->stream)) ? -1 : 0;
}

static int checked_sync(void *context, void *file)
{
    (void)context;
    if (host.fail_sync) return X70_OTA_ERROR_IO;
    return adapter.ops.sync(adapter.ops.context, file);
}

static void make_dir(const char *path)
{
    FRESULT result = f_mkdir(path);
    if (result && result != FR_EXIST) {
        fprintf(stderr, "cannot create %s: %d\n", path, result);
        exit(2);
    }
}

static void put_file(const char *path, const void *data, size_t length)
{
    void *file = 0;
    const unsigned char *cursor = data;
    int result = file_ops.open(file_ops.context, path, X70_OTA_OPEN_WRITE, &file);
    if (result || (result = file_ops.write(file_ops.context, file, cursor,
                                         (unsigned int)length))
            || (result = file_ops.close(file_ops.context, file))) {
        fprintf(stderr, "cannot write %s: %d\n", path, result);
        exit(2);
    }
}

static void put_text(const char *path, const char *text)
{
    put_file(path, text, strlen(text));
}

static int exists(const char *path)
{
    uint32_t size;
    return file_ops.size(file_ops.context, path, &size) == 0;
}

static int read_text(const char *path, char *out, size_t capacity)
{
    void *file = 0;
    int result = file_ops.open(file_ops.context, path, X70_OTA_OPEN_READ, &file);
    if (result) return -1;
    result = file_ops.read(file_ops.context, file, out, (unsigned int)(capacity - 1));
    if (result >= 0) out[result] = 0;
    if (file_ops.close(file_ops.context, file) && result >= 0)
        result = X70_OTA_ERROR_IO;
    return result;
}

static int host_remove(void *context, const char *path)
{
    (void)context;
    return file_ops.remove(file_ops.context, path);
}
