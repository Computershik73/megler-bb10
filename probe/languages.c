/*
 * The languages the phone's user types in, as BlackBerry's input method lists them (ictrl_get_locales; app/bb10/imf.h, imf_language): read alone, nothing is changed.   languages
 * In the order they come, the letters of each pair as they lie in memory, and the layout.
 */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include "../app/bb10/imf.h"

int main(void)
{
    void *lib = dlopen("libinput_client.so.1", RTLD_NOW | RTLD_LOCAL | RTLD_GROUP);
    int32_t (*init)(void) = lib ? (int32_t (*)(void))dlsym(lib, "imf_client_init") : NULL;
    imf_language *(*get)(uint32_t *) = lib ? (imf_language *(*)(uint32_t *))dlsym(lib, "ictrl_get_locales") : NULL, *all;
    uint32_t n = 0, i;
    int turn;
    if (!init || !get) { printf("no library: %s\n", dlerror()); return 1; }
    printf("init %d, ictrl_set_locale %s\n", (int)init(), dlsym(lib, "ictrl_set_locale") ? "is there" : "is not there");
    for (turn = 0; turn < 2; turn++) {
        all = get(&n);
        printf("%u languages at %p\n", (unsigned)n, (void *)all);
        for (i = 0; all && i < n && i < 20; i++) {
            const char *l = (const char *)&all[i].language, *c = (const char *)&all[i].country;
            printf("  %.2s %.2s (%04x %04x) %s\n", l, c, all[i].language, all[i].country, all[i].variant ? all[i].variant : "-");
        }
    }
    return 0;
}
