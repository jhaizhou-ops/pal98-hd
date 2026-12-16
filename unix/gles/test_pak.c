#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern int PAL_OpenPak(const char *);

// Exiting during a cutscene can leave buffered streams alive through atexit.
static FILE *pending;
static void finish_read(void)
{
    if (pending) {
        assert(fseek(pending, 0, SEEK_SET) == 0);
        assert(fgetc(pending) == 'a');
        assert(fclose(pending) == 0);
    }
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    assert(atexit(finish_read) == 0);
    int status = PAL_OpenPak(argv[1]);
    if (!strcmp(argv[2], "reject")) {
        assert(status != 0);
        return 0;
    }
    assert(status == 0);
    const char *path = "./pak/game/sss.mkf";
    assert(access(path, F_OK) == 0 && access(path, W_OK) != 0);
    assert(!fopen(path, "wb") && !fopen(path, "rb+"));
    FILE *a = fopen(path, "rb"), *b = fopen(path, "rb");
    assert(a && b);
    assert(!fseek(a, -1, SEEK_END) && fgetc(a) == 'c');
    assert(fgetc(a) == EOF && fgetc(b) == 'a');
    assert(fseek(a, 1, SEEK_END) != 0);
    rewind(a);
    assert(fgetc(a) == 'a');
    fclose(a);
    fclose(b);
    SDL_PathInfo info;
    assert(SDL_GetPathInfo("./pak/hd2d_pack", &info) && info.type == SDL_PATHTYPE_DIRECTORY);
    int n = 0;
    char **names = SDL_GlobDirectory("./pak/hd2d_pack", "*.webp", 0, &n);
    assert(n == 1 && !strcmp(names[0], "x.webp") && !names[1]);
    SDL_free(names);
    size_t size;
    void *data = SDL_LoadFile(path, &size);
    assert(size == 3 && !memcmp(data, "abc", 3));
    SDL_free(data);
    SDL_IOStream *io = SDL_IOFromFile(path, "rb");
    assert(io && SDL_GetIOSize(io) == 3 && SDL_CloseIO(io));
    assert(!SDL_IOFromFile(path, "w"));
    assert(!fopen("./pak/game/missing", "rb"));
    pending = fopen(path, "rb");
    assert(pending && fgetc(pending) == 'a');
    FILE *save = fopen("1.rpg", "wb");
    assert(save && fclose(save) == 0 && !access("1.rpg", F_OK));
    return 0;
}
