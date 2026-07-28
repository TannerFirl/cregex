/* Minimal, deterministic before/after benchmark harness for the Pike VM
 * capture-copying optimization in src/vm.c.
 *
 * Compiles a pattern with a single capture group (few 'nsaves' slots
 * relative to the caller-requested REGEX_VM_MAX_MATCHES == 20), then runs
 * it repeatedly against a long, fixed input string, requesting the full
 * 20-slot 'matches' buffer on every call (the common usage pattern seen in
 * tests/cli.c). This exercises vm_add_thread/vm_run_with_threads capture
 * propagation on every character-consuming thread transition, which is
 * exactly the code path the optimization changes.
 *
 * Prints exactly one line: PERF_TIME_SEC=<float seconds>
 */
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <cregex.h>

#define NMATCHES 20
#define ITERATIONS 400000

static char *build_input(size_t n)
{
    char *s = malloc(n + 1);
    if (!s) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    /* Deterministic, repeating pattern of characters that mostly do NOT
     * match, so the VM keeps many threads alive scanning forward, plus
     * periodic 'a' runs that do match the pattern below.
     */
    static const char cycle[] =
        "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxaaaaaaaaaaaaaaaabbbbbbbbbb"
        "yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyaaaaaaaaaaaaaaaabbbbbbbbbb";
    size_t clen = sizeof(cycle) - 1;
    for (size_t i = 0; i < n; ++i)
        s[i] = cycle[i % clen];
    s[n] = '\0';
    return s;
}

int main(void)
{
    /* One capture group -> program->nsaves == 4 (2 * ncaptures, including
     * the implicit whole-match capture), far fewer than the 20 slots the
     * caller requests below.
     */
    const char *pattern = "(a+)b+";
    cregex_node_t *root = cregex_parse(pattern);
    if (!root) {
        fprintf(stderr, "parse failed\n");
        return 1;
    }

    cregex_program_t *program = cregex_compile_node(root);
    if (!program) {
        fprintf(stderr, "compile failed\n");
        cregex_parse_free(root);
        return 1;
    }

    char *input = build_input(20000);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    long total_matches = 0;
    for (int i = 0; i < ITERATIONS; ++i) {
        const char *matches[NMATCHES] = {0};
        total_matches += cregex_program_run(program, input, matches, NMATCHES);
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);

    double elapsed = (t1.tv_sec - t0.tv_sec) +
                      (t1.tv_nsec - t0.tv_nsec) / 1e9;

    /* Prevent the optimizer from discarding the loop; not timed. */
    fprintf(stderr, "total_matches=%ld\n", total_matches);

    printf("PERF_TIME_SEC=%.9f\n", elapsed);

    free(input);
    cregex_compile_free(program);
    cregex_parse_free(root);
    return 0;
}
