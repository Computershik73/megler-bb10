/*
 * The core's self-tests (megler_selftest, megler_storage_check, megler_net_check: mg_diag.c) are not in the player: on
 * BB10 they run as their own program, mg_tests (tools/build-tests-qnx.sh). Asked for here, each says so and fails.
 */
#include "../../core/tests/mg_net_tests.h"
#include "../../core/tests/mg_storage_tests.h"
#include "../../core/tests/mg_tests.h"

int mg_tests_run(const char *libdir, const char *scratch, mg_test_sink sink, void *user)
{
    (void)libdir;
    (void)scratch;
    if (sink) sink("the self-tests are a program of their own on BlackBerry 10 (mg_tests), not in the player", user);
    return 1;
}

int mg_storage_check_run(const char *const *names, int count, mg_test_sink sink, void *user, int *checks)
{
    (void)names;
    (void)count;
    if (checks) *checks = 0;
    if (sink) sink("the storage check is in mg_tests on BlackBerry 10, not in the player", user);
    return 1;
}

int mg_net_check_run(const char *public_host, const char *path, mg_test_sink sink, void *user, int *checks, int *refused)
{
    (void)public_host;
    (void)path;
    if (checks) *checks = 0;
    if (refused) *refused = 0;
    if (sink) sink("the network check is in mg_tests on BlackBerry 10, not in the player", user);
    return 1;
}
