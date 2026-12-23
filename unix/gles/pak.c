// Linux only. The ./pak/ namespace is read-only and never touches the filesystem.
// Build once before any workers start. Each reader owns its position; even a
// large AVI is streamed via pread, never copied to RAM or a temporary file.
#include <SDL3/SDL.h>
#include <minizip/unzip.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct { char *path; off64_t offset, size; } Entry;
static Entry *entries;
static int count, fd = -1;

// Reject aliases before indexing. Case-insensitive lookup is needed for
// original DOS filenames (e.g. MUS.MKF versus mus.mkf).
static bool valid_path(const char *path)
{
    if (strchr(path, '\\')) return false;
    while (*path) {
        size_t n = strcspn(path, "/");
        if (!n || (n == 1 && *path == '.') || (n == 2 && !memcmp(path, "..", 2)))
            return false;
        path += n;
        if (*path) path++;
    }
    return true;
}

static int compare(const void *a, const void *b)
{
    return SDL_strcasecmp(((const Entry *)a)->path, ((const Entry *)b)->path);
}

static int lower(const char *name)
{
    int l = 0, r = count;
    while (l < r) {
        int m = (l + r) / 2;
        if (SDL_strcasecmp(entries[m].path, name) < 0) l = m + 1;
        else r = m;
    }
    return l;
}

static const Entry *lookup(const char *name)
{
    int i = lower(name);
    return i < count && !SDL_strcasecmp(entries[i].path, name) ? entries+i : NULL;
}

static const char *member(const char *path)
{
    if (!entries || !path) return NULL;
    while (!strncmp(path, "./", 2)) path += 2;
    return !strncmp(path, "pak/", 4) ? path+4 : NULL;
}

static void release(void)
{
    for (int i = 0; i < count; i++) free(entries[i].path);
    free(entries);
    entries = NULL;
    count = 0;
    if (fd >= 0) close(fd);
    fd = -1;
}

static int index_zip(unzFile zip, off64_t length)
{
    unz_global_info64 global;
    if (unzGetGlobalInfo64(zip, &global) || !global.number_entry || global.number_entry > 200000)
        return -1;
    entries = calloc(global.number_entry, sizeof(*entries));
    if (!entries) return -1;
    for (int rc = unzGoToFirstFile(zip); ; rc = unzGoToNextFile(zip)) {
        if (rc == UNZ_END_OF_LIST_OF_FILE) break;
        unz_file_info64 info;
        char path[1024];
        if (rc != UNZ_OK || unzGetCurrentFileInfo64(zip, &info, path, sizeof(path), NULL,0,NULL,0)
            || !info.size_filename || info.size_filename >= sizeof(path)
            || info.size_filename != strlen(path) || !valid_path(path)
            || info.compression_method || (info.flag & 1)
            || info.compressed_size != info.uncompressed_size) return -1;
        if (path[info.size_filename-1] == '/') continue;
        if (count >= global.number_entry || unzOpenCurrentFile(zip)) return -1;
        ZPOS64_T at = unzGetCurrentFileZStreamPos64(zip);
        if (unzCloseCurrentFile(zip) || !at || at > (ZPOS64_T)length ||
            info.uncompressed_size > (ZPOS64_T)length-at) return -1;
        entries[count] = (Entry){strdup(path), at, info.uncompressed_size};
        if (!entries[count].path) return -1;
        count++;
    }
    qsort(entries, count, sizeof(Entry), compare);
    for (int i=1; i<count; i++) if (!compare(entries+i-1, entries+i)) return -1;
    return lookup("pal98pak.json") && lookup("game/sss.mkf") &&
           lookup("hd2d_pack/glyphs.tsv") && lookup("hd2d_pack/manifest.json") ? 0 : -1;
}

int PAL_OpenPak(const char *file)
{
    // glibc may seek buffered cookie streams after atexit handlers run
    // (e.g. quit mid-RNG). Keep the successful index and fd for process life.
    if (fd >= 0) return -1;
    struct stat64 st;
    fd = open64(file, O_RDONLY | O_CLOEXEC);
    if (fd >= 0 && !fstat64(fd, &st) && S_ISREG(st.st_mode)) {
        char source[64];
        snprintf(source, sizeof(source), "/proc/self/fd/%d", fd);
        unzFile zip = unzOpen64(source);
        if (zip) {
            int rc = index_zip(zip, st.st_size);
            unzClose(zip);
            if (!rc) {
                fprintf(stderr, "PAL98PAK: %d stored files\n", count);
                return 0;
            }
        }
    }
    release();
    fprintf(stderr, "无法读取资源包，请使用原始未加密、无 ZIP 压缩的 .pal98pak\n");
    return -1;
}

typedef struct { const Entry *entry; off64_t pos; } Reader;

static ssize_t read_part(void *cookie, char *buf, size_t size)
{
    Reader *r = cookie;
    off64_t left = r->entry->size - r->pos;
    if (!left || !size) return 0;
    if (size > (size_t)left) size = left;
    ssize_t n;
    do n = pread64(fd, buf, size, r->entry->offset + r->pos);
    while (n < 0 && errno == EINTR);
    if (!n) { errno = EIO; return -1; }
    if (n > 0) r->pos += n;
    return n;
}

static int seek_part(void *cookie, off64_t *offset, int whence)
{
    Reader *r = cookie;
    off64_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? r->pos : r->entry->size;
    if (*offset < -base || *offset > r->entry->size-base) { errno=EINVAL; return -1; }
    r->pos = *offset += base;
    return 0;
}

static int close_part(void *cookie) { free(cookie); return 0; }

// GNU ld --wrap applies only to references linked into this executable.
// Saves, configuration and every path outside ./pak/ retain normal I/O.
extern FILE *__real_fopen(const char *, const char *);
FILE *__wrap_fopen(const char *path, const char *mode)
{
    const char *name = member(path);
    if (!name) return __real_fopen(path, mode);
    if (*mode!='r' || strchr(mode,'+')) { errno=EROFS; return NULL; }
    const Entry *e = lookup(name);
    if (!e) { errno=ENOENT; return NULL; }
    Reader *r = calloc(1,sizeof(*r));
    if (!r) return NULL;
    r->entry = e;
    FILE *fp = fopencookie(r, "rb", (cookie_io_functions_t){read_part,NULL,seek_part,close_part});
    if (!fp) free(r);
    return fp;
}

extern int __real_access(const char *, int);
int __wrap_access(const char *path, int mode)
{
    const char *name = member(path);
    if (!name) return __real_access(path,mode);
    if (!lookup(name)) { errno=ENOENT; return -1; }
    if (mode & (W_OK|X_OK)) { errno=EACCES; return -1; }
    return 0;
}

extern void *__real_SDL_LoadFile(const char *,size_t *);
void *__wrap_SDL_LoadFile(const char *path, size_t *size)
{
    const char *name = member(path);
    if (!name) return __real_SDL_LoadFile(path,size);
    if (size) *size = 0;
    const Entry *e = lookup(name);
    if (!e || e->size > 64*1024*1024) return NULL;
    char *data = SDL_malloc(e->size+1);
    if (!data) return NULL;
    Reader r = {e,0};
    while (r.pos < e->size) {
        if (read_part(&r, data+r.pos, e->size-r.pos) <= 0) { SDL_free(data); return NULL; }
    }
    data[e->size]=0;
    if (size) *size=e->size;
    return data;
}

extern SDL_IOStream *__real_SDL_IOFromFile(const char *, const char *);
SDL_IOStream *__wrap_SDL_IOFromFile(const char *path, const char *mode)
{
    if (!member(path)) return __real_SDL_IOFromFile(path,mode);
    if (*mode!='r' || strchr(mode,'+')) return NULL;
    size_t size;
    void *data=__wrap_SDL_LoadFile(path,&size);
    if (!data) return NULL;
    SDL_IOStream *io=SDL_IOFromConstMem(data,size);
    if (!io || !SDL_SetPointerProperty(SDL_GetIOProperties(io),
                SDL_PROP_IOSTREAM_MEMORY_FREE_FUNC_POINTER,SDL_free)) {
        if (io) SDL_CloseIO(io);
        SDL_free(data);
        return NULL;
    }
    return io;
}

static int directory(const char *name, char *prefix, size_t size)
{
    int n=snprintf(prefix,size,"%s/",name);
    if (n<1 || (size_t)n>=size) return -1;
    int i=lower(prefix);
    return i<count && !SDL_strncasecmp(entries[i].path,prefix,n) ? i : -1;
}

extern bool __real_SDL_GetPathInfo(const char *, SDL_PathInfo *);
bool __wrap_SDL_GetPathInfo(const char *path, SDL_PathInfo *info)
{
    const char *name=member(path);
    if (!name) return __real_SDL_GetPathInfo(path,info);
    char prefix[1024];
    const Entry *e=lookup(name);
    if (!e && directory(name,prefix,sizeof(prefix))<0) return false;
    if (info) {
        SDL_zerop(info);
        info->type=e ? SDL_PATHTYPE_FILE : SDL_PATHTYPE_DIRECTORY;
        info->size=e ? e->size : 0;
    }
    return true;
}

// The HD renderer enumerates one level at a time. SDL frees only the array;
// names point into the immutable index, valid until process shutdown.
extern char **__real_SDL_GlobDirectory(const char *,const char *,SDL_GlobFlags,int *);
char **__wrap_SDL_GlobDirectory(const char *path,const char *pattern,SDL_GlobFlags flags,int *total)
{
    const char *name=member(path);
    if (!name) return __real_SDL_GlobDirectory(path,pattern,flags,total);
    if (total) *total=0;
    char prefix[1024];
    int first=directory(name,prefix,sizeof(prefix));
    if (first<0) return NULL;
    size_t len=strlen(prefix);
    int n=0;
    char **out=NULL;
    for (int i=first; i<count && !SDL_strncasecmp(entries[i].path,prefix,len); i++) {
        char *leaf=entries[i].path+len;
        if (strchr(leaf,'/') || (pattern && fnmatch(pattern,leaf,flags&SDL_GLOB_CASEINSENSITIVE ? FNM_CASEFOLD : 0))) continue;
        if (!(n%256)) {
            char **next=SDL_realloc(out,(n+257)*sizeof(*out));
            if (!next) { SDL_free(out); return NULL; }
            out=next;
        }
        out[n++]=leaf;
    }
    if (out) out[n]=NULL;
    if (total) *total=n;
    return out;
}
