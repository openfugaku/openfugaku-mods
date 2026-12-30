/* Deferred Cardio boundary shared by the NAND job and lease checks. */
static int closes, last_bytes;
static int ranges = 1;          /* the SD card service writes at an offset */

bool FM_Cardio_supports(enum FM_CardioCapability capability) { return capability != FM_CARDIO_RANGE_WRITES || ranges; }

FM_CardioMedium FM_CardioCurrentMedium(void) { return 3; }

static void finish_request(struct FM_CardioJob *job, int status)
{
    if (job->op == FM_CARDIO_STREAM_WRITE && (job->size || status)) {
        job->handle = 0;
        ++closes;
    }
    if (job->op == FM_CARDIO_WRITE_AT) ++closes;
    job->state = status ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    job->status = status;
}

int FM_Cardio_streamOpen(const struct FM_CardioJob *job)
{
    return job->op == FM_CARDIO_STREAM_WRITE && job->state == FM_CARDIO_DONE && job->handle;
}

int FM_Cardio_streamWrite(struct FM_CardioJob *job, char *data, int size, int final)
{
    assert(FM_Cardio_streamOpen(job));
    accept_write(job, data, size);
    job->size = final;
    defer(job);
    return 0;
}

int FM_Cardio_streamStart(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                         char *data, int size, int final)
{
    assert(medium == FM_CardioCurrentMedium());
    assert(!FM_Cardio_streamOpen(job) && !strcmp(folder, "BACKUP"));
    assert(strlen(name) == 11);
    job->op = FM_CARDIO_STREAM_WRITE;
    job->handle = 9;
    job->state = FM_CARDIO_DONE;
    return FM_Cardio_streamWrite(job, data, size, final);
}

/* The image's last byte, added to the closed file. */
int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                      char *data, int size, unsigned int offset)
{
    assert(medium == FM_CardioCurrentMedium() && ranges);
    assert(!FM_Cardio_streamOpen(job) && !strcmp(folder, "BACKUP") && strlen(name) == 11);
    assert(data == (char *)buffer && data[0] == data[FM_NAND_BLOCK_BYTES - 1] && size == 1);
    assert(closes && offset == 2u * FM_NAND_BLOCK_BYTES - 1);
    ++last_bytes;
    job->op = FM_CARDIO_WRITE_AT;
    defer(job);
    return 0;
}

int FM_Cardio_streamClose(struct FM_CardioJob *job)
{
    assert(FM_Cardio_streamOpen(job));
    job->size = 1;
    defer(job);
    return 0;
}
