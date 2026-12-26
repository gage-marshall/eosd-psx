/* Files: the host over the board while one serves, else EOSD.DAT on the disc (fs.c, tools/pack.py) */
int fs_init(void);                  /* 0: files can be read */
int fs_on_disc(void);               /* 1 when they come from the disc */
int fs_load(char *name, void *buf, int max);    /* a whole file, at most max bytes: bytes read, or -1 */
int fs_open(char *name);            /* a handle, or -1 */
int fs_read(int fd, void *buf, int len);
int fs_seek(int fd, int off);       /* from the start */
void fs_close(int fd);
