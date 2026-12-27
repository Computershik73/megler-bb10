/*
 * What the phone has for text beyond one glyph a character: its FreeType's colour glyphs (NotoColorEmoji.ttf's pictures, PNG inside the font)
 * and its HarfBuzz (libharfbuzzng.so.0, which the browser shapes with; no header of it in the SDK), and how long each takes.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ft2build.h>
#include FT_FREETYPE_H

typedef struct { uint32_t codepoint, mask, cluster, var1, var2; } hb_info;
typedef struct { int32_t x_advance, y_advance, x_offset, y_offset; uint32_t var; } hb_pos;
#define HB(X) \
    X(const char *, hb_version_string, (void)) \
    X(void *, hb_blob_create, (const char *, unsigned, int, void *, void *)) \
    X(void *, hb_face_create, (void *, unsigned)) \
    X(void *, hb_font_create, (void *)) \
    X(void, hb_ot_font_set_funcs, (void *)) \
    X(void, hb_font_set_scale, (void *, int, int)) \
    X(void *, hb_buffer_create, (void)) \
    X(void, hb_buffer_add_utf16, (void *, const uint16_t *, int, unsigned, int)) \
    X(void, hb_buffer_guess_segment_properties, (void *)) \
    X(int, hb_buffer_get_direction, (void *)) \
    X(uint32_t, hb_buffer_get_script, (void *)) \
    X(void, hb_buffer_clear_contents, (void *)) \
    X(void, hb_buffer_reset, (void *)) \
    X(void, hb_shape, (void *, void *, const void *, unsigned)) \
    X(hb_info *, hb_buffer_get_glyph_infos, (void *, unsigned *)) \
    X(hb_pos *, hb_buffer_get_glyph_positions, (void *, unsigned *)) \
    X(uint32_t, hb_unicode_script, (void *, uint32_t)) \
    X(void *, hb_unicode_funcs_get_default, (void)) \
    X(void *, hb_ft_font_create, (void *, void *)) \
    X(void *, hb_font_funcs_create, (void)) \
    X(void, hb_font_set_funcs, (void *, void *, void *, void *))
#define DECL(r, n, a) static r (*p_##n) a;
HB(DECL)

static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

static void shape(const char *what, const char *path, const uint16_t *text, int n)
{
    static char *bytes; static size_t size;
    FILE *f = fopen(path, "rb");
    void *blob, *face, *font, *buf;
    unsigned got = 0, i, k;
    hb_info *in; hb_pos *po;
    double t0;
    if (!f) { printf("%s: no %s\n", what, path); return; }
    fseek(f, 0, SEEK_END); size = (size_t)ftell(f); rewind(f); bytes = malloc(size); fread(bytes, 1, size, f); fclose(f);
    t0 = ms();
    blob = p_hb_blob_create(bytes, (unsigned)size, 1, NULL, NULL);
    face = p_hb_face_create(blob, 0);
    font = p_hb_font_create(face);
    if (p_hb_ot_font_set_funcs) p_hb_ot_font_set_funcs(font);
    p_hb_font_set_scale(font, 2048, 2048);
    buf = p_hb_buffer_create();
    printf("%s: a font of HarfBuzz's in %.2f ms", what, ms() - t0);
    for (k = 0; k < 3; k++) {
        p_hb_buffer_reset ? p_hb_buffer_reset(buf) : p_hb_buffer_clear_contents(buf);
        p_hb_buffer_add_utf16(buf, text, n, 0, n);
        p_hb_buffer_guess_segment_properties(buf);
        t0 = ms();
        p_hb_shape(font, buf, NULL, 0);
        printf(", shaped in %.3f", ms() - t0);
    }
    in = p_hb_buffer_get_glyph_infos(buf, &got); po = p_hb_buffer_get_glyph_positions(buf, &got);
    printf(" ms; direction %d, script %c%c%c%c, %d units to %u glyphs:", p_hb_buffer_get_direction(buf), (int)(p_hb_buffer_get_script(buf) >> 24), (int)(p_hb_buffer_get_script(buf) >> 16 & 255),
           (int)(p_hb_buffer_get_script(buf) >> 8 & 255), (int)(p_hb_buffer_get_script(buf) & 255), n, got);
    for (i = 0; i < got; i++) printf(" %u@%u+%d(%d,%d)", in[i].codepoint, in[i].cluster, po[i].x_advance, po[i].x_offset, po[i].y_offset);
    printf("\n");
}

int main(void)
{
    static const uint16_t salam[] = { 0x0633, 0x0644, 0x0627, 0x0645 }, hindi[] = { 0x0939, 0x093F, 0x0928, 0x094D, 0x0926, 0x0940 }, hebrew[] = { 0x05E9, 0x05DC, 0x05D5, 0x05DD },
        latin[] = { 'A', 'V', 'A', 'T', 'a', 'r', ' ', 'f', 'i' }, flag[] = { 0xD83C, 0xDDF7, 0xD83C, 0xDDFA }, thai[] = { 0x0E17, 0x0E35, 0x0E48 }, keycap[] = { '1', 0xFE0F, 0x20E3 },
        skin[] = { 0xD83D, 0xDC4D, 0xD83C, 0xDFFD }, family[] = { 0xD83D, 0xDC68, 0x200D, 0xD83D, 0xDC69, 0x200D, 0xD83D, 0xDC67 };
    static const char M[] = "/usr/fonts/font_repository/monotype/";
    char path[256];
    void *h = dlopen("libharfbuzzng.so.0", RTLD_NOW);
    FT_Library ft;
    FT_Face f;
    int a, b, c;
    FT_Init_FreeType(&ft);
    FT_Library_Version(ft, &a, &b, &c);
    printf("FreeType %d.%d.%d\n", a, b, c);
    snprintf(path, sizeof(path), "%sNotoColorEmoji.ttf", M);
    if (FT_New_Face(ft, path, 0, &f) == 0) {
        static const uint32_t some[] = { 0x1F600, 0x2764, 0x1F44D, 0x1F1F7, 0x1F914, 0x1F929, 0x1F970, 0x1FAE0, 0x1F525, 0x1F602, 0x231A, 0x31, 0x1F468, 0x1F3FD };
        double t0;
        unsigned i;
        printf("NotoColorEmoji: flags 0x%lx, %ld glyphs, %d sizes, em %d, ascender %d descender %d\n", f->face_flags, f->num_glyphs, f->num_fixed_sizes, f->units_per_EM, f->ascender, f->descender);
        for (i = 0; i < (unsigned)f->num_fixed_sizes; i++) printf("  size %d: %dx%d, ppem %ld\n", i, f->available_sizes[i].width, f->available_sizes[i].height, f->available_sizes[i].y_ppem >> 6);
        printf("  select %d\n", FT_Select_Size(f, 0));
        for (i = 0; i < sizeof(some) / 4; i++) {
            FT_UInt g = FT_Get_Char_Index(f, some[i]);
            int e;
            t0 = ms();
            e = g ? FT_Load_Glyph(f, g, FT_LOAD_COLOR) : -1;
            printf("  U+%X: glyph %u, load %d, format %c%c%c%c, bitmap %dx%d mode %d, left %d top %d advance %ld, %.2f ms\n", some[i], g, e, g ? (int)(f->glyph->format >> 24) : '-', g ? (int)(f->glyph->format >> 16 & 255) : '-',
                   g ? (int)(f->glyph->format >> 8 & 255) : '-', g ? (int)(f->glyph->format & 255) : '-', (int)f->glyph->bitmap.width, (int)f->glyph->bitmap.rows, f->glyph->bitmap.pixel_mode, f->glyph->bitmap_left, f->glyph->bitmap_top,
                   f->glyph->advance.x >> 6, ms() - t0);
        }
    }
    if (!h) { printf("no HarfBuzz: %s\n", dlerror()); return 0; }
#define GET(r, n, a) p_##n = (r (*) a)dlsym(h, #n); if (!p_##n) printf("no %s\n", #n);
    HB(GET)
    if (p_hb_version_string) printf("HarfBuzz %s\n", p_hb_version_string());
#define SHAPE(what, file, t) snprintf(path, sizeof(path), "%s%s", M, file), shape(what, path, t, (int)(sizeof(t) / 2))
    SHAPE("Arabic", "UniversNextArabic-Regular.ttf", salam);
    SHAPE("Arabic, Arial", "arial.ttf", salam);
    SHAPE("Hebrew", "arialhebrew.ttf", hebrew);
    SHAPE("Hindi", "DevanagariOTS.ttf", hindi);
    SHAPE("Thai", "TahomaThai.ttf", thai);
    SHAPE("Latin, Arial", "arial.ttf", latin);
    SHAPE("a flag", "NotoColorEmoji.ttf", flag);
    SHAPE("a keycap", "NotoColorEmoji.ttf", keycap);
    SHAPE("a thumb of a skin", "NotoColorEmoji.ttf", skin);
    SHAPE("a family", "NotoColorEmoji.ttf", family);
    shape("Latin, Roboto", "/accounts/1000/shared/misc/megler/android/fonts/Roboto-Regular.ttf", latin, 9);
    return 0;
}
