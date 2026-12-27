/*
 * What BlackBerry 10's vsnprintf makes of what Android's apps ask of theirs, against what bionic answers: the core gives a guest's
 * printf family the host's. Built for the phone or for a PC's glibc, which is as bionic here.
 */
#include <errno.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static sigjmp_buf back;
static void caught(int s) { siglongjmp(back, s); }
#define TRY(want, ...) do { char b[200] = "?"; int n = -2; if (!sigsetjmp(back, 1)) n = snprintf(b, sizeof(b), __VA_ARGS__); else snprintf(b, sizeof(b), "(a crash)"); \
                            if (strcmp(b, want) || n != (int)strlen(want)) { bad++; printf("differs: %-28s gives \"%s\" (%d), bionic \"%s\"\n", #__VA_ARGS__, b, n, want); } all++; } while (0)

int main(void)
{
    volatile int bad = 0, all = 0;
    signal(SIGSEGV, caught);
    signal(SIGBUS, caught);
    TRY("(null)", "%s", (char *)NULL);
    TRY("[  (null)]", "[%8s]", (char *)NULL);
    TRY("[(null)  ]", "[%-8s]", (char *)NULL);
    TRY("[(nu]", "[%.3s]", (char *)NULL);
    TRY("0x1234", "%p", (void *)0x1234);
    TRY("0x0", "%p", (void *)0);
    TRY("[    0x1234]", "[%10p]", (void *)0x1234);
    TRY("b a", "%2$s %1$s", "a", "b");
    TRY("7 07", "%1$d %1$02d", 7);
    TRY("5 -5 5", "%zu %zd %td", (size_t)5, (size_t)-5, (ptrdiff_t)5);
    TRY("-1 255 -1 65535", "%hhd %hhu %hd %hu", -1, 255, -1, 65535);
    TRY("-9223372036854775807 18446744073709551615", "%lld %llu", -9223372036854775807ll, ~0ull);
    TRY("123 123", "%jd %ju", (intmax_t)123, (uintmax_t)123);
    TRY("inf -inf nan", "%f %f %f", INFINITY, -INFINITY, NAN);
    TRY("INF NAN", "%F %E", INFINITY, NAN);
    TRY("1.000000e+10 1e+10 1E-05", "%e %g %G", 1e10, 1e10, 1e-5);
    TRY("0x1p+0 0x1.8p+1", "%a %a", 1.0, 3.0);
    TRY("0.1 0.30000000000000004 0.1", "%g %.17g %.15g", 0.1, 0.1 + 0.2, 0.1);
    TRY("2 4 0.5 1", "%.0f %.0f %.1f %.0f", 2.5, 3.5, 0.45, 0.5000001);
    TRY("123456789012345680000.000000", "%f", 1.2345678901234568e20);
    TRY("[+5] [ 5] [005] [5  ] [0x5] [05]", "[%+d] [% d] [%03d] [%-3d] [%#x] [%#o]", 5, 5, 5, 5, 5, 5);
    TRY("[   12] [12   ] [3.14]", "[%*d] [%-*d] [%.*f]", 5, 12, 5, 12, 2, 3.14159);
    TRY("[ab] [abc]", "[%.*s] [%.*s]", 2, "abcdef", -1, "abc");
    TRY("wide", "%ls", L"wide");
    TRY("A", "%lc", (wint_t)L'A');
    TRY("%", "%%");
    TRY("[]", "[%.0d]", 0);
    TRY("0", "%#x", 0);
    TRY("1.", "%#.0f", 1.0);
    TRY("1.5 1.5", "%.1f %.1f", 1.5, 1.5);
    TRY("abc\001", "abc%c", 1);
    errno = ENOENT;
    TRY("No such file or directory", "%m");
    TRY("\320\237\321\200\320\270", "%s", "\320\237\321\200\320\270");
    TRY("[\320\237]", "[%.2s]", "\320\237\321\200");
    TRY("00000001.500", "%012.3f", 1.5);
    TRY("1e-07 0.0001 100000 1e+06", "%g %g %g %g", 1e-7, 1e-4, 1e5, 1e6);
    printf("%d of %d differ\n", bad, all);
    return 0;
}
