/*
 * Files: from the host over the board while one is serving (development), else from EOSD.DAT on the
 * disc (tools/pack.py): an index of (FNV-1a hash of the path, first sector, size), each file on whole
 * sectors of its own.
 *
 * A CD read stops the XA music (the drive can do one or the other) and starts it again where it was,
 * after: music_hold and music_release.
 */
#include <stdio.h>
#include "types.h"
#include "host.h"
#include "cd.h"
#include "fs.h"
#include "music.h"

#define MAX_FILES   256
#define MAX_OPEN    2
#define SECTOR      2048

typedef struct { u32 hash, sector, size; } Entry;
typedef struct { Entry *e; u32 pos; } Handle;

static int mode;                    /* 0 none, 1 host, 2 CD */
static int base_lba, nfiles;
static u32 raw[(8 + 12 * MAX_FILES + SECTOR - 1) / SECTOR * SECTOR / 4];  /* the index as read */
static Entry *index_;
static Handle open_[MAX_OPEN];
static u32 bounce[SECTOR / 4];
static int bounce_lba = -1;

static u32 fnv1a(char *s)
{
    u32 h = 0x811C9DC5u;

    while (*s)
        h = (h ^ (u8)*s++) * 0x01000193u;
    return h;
}

static Entry *lookup(char *name)
{
    u32 h = fnv1a(name);
    int lo = 0, hi = nfiles - 1, mid;

    while (lo <= hi) {
        mid = (lo + hi) >> 1;
        if (index_[mid].hash == h)
            return &index_[mid];
        if (index_[mid].hash < h)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return 0;
}

int fs_init(void)
{
    int size, n;
    u32 flags = 0;

    if (host_present() && (host_load("test/flags.bin", &flags, 4) != 4 || !(flags & 8))) {
        mode = 1;                               /* (flag 8, padscript.py --disc: the disc all the same) */
        return 0;
    }
    mode = 0;
    if (cd_init() || cd_find("EOSD.DAT;1", &base_lba, &size) || cd_read(base_lba, 1, raw) ||
        raw[0] != 0x304B5045) {                 /* 'EPK0' */
        printf("fs: no host and no EOSD.DAT on a disc\n");
        return -1;
    }
    nfiles = (int)raw[1];
    n = (8 + 12 * nfiles + SECTOR - 1) / SECTOR;
    if (nfiles > MAX_FILES || (n > 1 && cd_read(base_lba, n, raw))) {
        printf("fs: the index is too big, or did not read\n");
        return -1;
    }
    index_ = (Entry *)(raw + 2);
    mode = 2;
    printf("fs: %d files on the disc at %d\n", nfiles, base_lba);
    return 0;
}

int fs_on_disc(void)
{
    return mode == 2;
}

/* sector s of the pack into the bounce buffer, unless it is there already */
static int fill(int s)
{
    if (bounce_lba == s)
        return 0;
    bounce_lba = -1;
    if (cd_read(base_lba + s, 1, bounce))
        return -1;
    bounce_lba = s;
    return 0;
}

static int cd_part(Entry *e, u32 pos, u8 *dst, int len)
{
    int got = 0, n, off, s, whole;
    u8 *src;

    if (pos >= e->size)
        return 0;
    if ((u32)len > e->size - pos)
        len = (int)(e->size - pos);
    music_hold();
    while (got < len) {
        s = (int)(e->sector + pos / SECTOR);
        off = (int)(pos % SECTOR);
        whole = (len - got) / SECTOR;
        if (!off && whole && !((u32)dst & 3)) {     /* whole sectors straight into place */
            if (cd_read(base_lba + s, whole, dst))
                break;
            if (bounce_lba >= s && bounce_lba < s + whole)
                bounce_lba = -1;
            n = whole * SECTOR;
        } else {                                    /* a piece, through the bounce buffer */
            if (fill(s))
                break;
            n = SECTOR - off;
            if (n > len - got)
                n = len - got;
            src = (u8 *)bounce + off;
            {
                int i;

                for (i = 0; i < n; i++)
                    dst[i] = src[i];
            }
        }
        dst += n;
        pos += (u32)n;
        got += n;
    }
    music_release();
    return got;
}

int fs_load(char *name, void *buf, int max)
{
    Entry *e;

    if (mode == 1)
        return host_load(name, buf, max);
    if (mode != 2 || !(e = lookup(name)))
        return -1;
    return cd_part(e, 0, (u8 *)buf, max);
}

int fs_open(char *name)
{
    Entry *e;
    int i;

    if (mode == 1)
        return host_open(name, HOST_READ);
    if (mode != 2 || !(e = lookup(name)))
        return -1;
    for (i = 0; i < MAX_OPEN; i++)
        if (!open_[i].e) {
            open_[i].e = e;
            open_[i].pos = 0;
            return i;
        }
    return -1;
}

int fs_read(int fd, void *buf, int len)
{
    Handle *h;
    int n;

    if (mode == 1)
        return host_read(fd, buf, len);
    if (fd < 0 || fd >= MAX_OPEN || !open_[fd].e)
        return -1;
    h = &open_[fd];
    n = cd_part(h->e, h->pos, (u8 *)buf, len);
    h->pos += (u32)n;
    return n;
}

int fs_seek(int fd, int off)
{
    if (mode == 1)
        return host_seek(fd, off, HOST_SET);
    if (fd < 0 || fd >= MAX_OPEN || !open_[fd].e || off < 0)
        return -1;
    open_[fd].pos = (u32)off;
    return off;
}

void fs_close(int fd)
{
    if (mode == 1)
        host_close(fd);
    else if (fd >= 0 && fd < MAX_OPEN)
        open_[fd].e = 0;
}
