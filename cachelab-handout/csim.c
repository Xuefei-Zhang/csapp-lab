/* Cache Lab: replay a data-access trace on a set-associative LRU cache. */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cachelab.h"

struct line {
    uint64_t tag;
    uint64_t last_use;  /* Zero denotes an unused line, even when tag == 0. */
};

struct cache {
    int s, ways, b;
    size_t sets;
    struct line *lines;
    uint64_t hits, misses, evictions;
};

static void usage(FILE *out, const char *prog)
{
    fprintf(out, "Usage: %s [-hv] -s <set bits> -E <ways> -b <block bits> "
                 "-t <trace file>\n"
                 "  -h  Show help\n"
                 "  -v  Show the outcome of each data access\n"
                 "  -s  Number of set index bits (0-63)\n"
                 "  -E  Lines per set (positive)\n"
                 "  -b  Number of block offset bits (0-63, s+b <= 64)\n"
                 "  -t  Path to the input trace\n", prog);
}

/* Return the first unconsumed character, or NULL for an invalid number. */
static const char *number(const char *text, int base, uint64_t *value)
{
    char *end;
    if (!isxdigit((unsigned char)*text))
        return NULL;
    errno = 0;
    *value = strtoull(text, &end, base);
    if (errno == ERANGE || end == text)
        return NULL;
    return end;
}

static int option_value(const char *arg)
{
    uint64_t value;
    const char *end = number(arg, 10, &value);
    if (!end || *end || value > INT_MAX)
        return -1;
    return (int)value;
}

enum access_result { HIT, MISS, MISS_EVICTION };

static enum access_result access_block(struct cache *cache, uint64_t address)
{
    uint64_t block = address >> cache->b;
    uint64_t tag = block >> cache->s;
    size_t set = block & (cache->sets - 1);
    struct line *lines = cache->lines + set * cache->ways;
    struct line *victim = lines;
    uint64_t now = cache->hits + cache->misses + 1;

    for (int i = 0; i < cache->ways; ++i) {
        /* Each set fills from left to right and has no holes. */
        if (!lines[i].last_use) {
            victim = &lines[i];
            break;
        }
        if (lines[i].tag == tag) {
            lines[i].last_use = now;
            ++cache->hits;
            return HIT;
        }
        if (lines[i].last_use < victim->last_use)
            victim = &lines[i];
    }

    int eviction = victim->last_use != 0;
    ++cache->misses;
    cache->evictions += eviction;
    *victim = (struct line){tag, now};
    return eviction ? MISS_EVICTION : MISS;
}

static const char *skip_space(const char *p)
{
    while (isspace((unsigned char)*p))
        ++p;
    return p;
}

static int replay_line(struct cache *cache, const char *line, int verbose)
{
    const char *p = skip_space(line);
    char op = *p++;
    uint64_t address, size;

    if (!op || op == 'I')
        return 1;
    if ((op != 'L' && op != 'S' && op != 'M') || !isspace((unsigned char)*p))
        return 0;
    p = number(skip_space(p), 16, &address);
    if (!p || *p != ',')
        return 0;
    p = number(p + 1, 10, &size);
    if (!p || !size || *skip_space(p))
        return 0;

    /* Each trace record refers to a single block. M is a load then a store. */
    static const char *const outcomes[] = {
        [HIT] = "hit", [MISS] = "miss", [MISS_EVICTION] = "miss eviction"
    };
    int accesses = op == 'M' ? 2 : 1;
    if (verbose)
        printf("%c %" PRIx64 ",%" PRIu64, op, address, size);
    for (int i = 0; i < accesses; ++i) {
        enum access_result result = access_block(cache, address);
        if (verbose)
            printf(" %s", outcomes[result]);
    }
    if (verbose)
        putchar('\n');
    return 1;
}

static int replay(struct cache *cache, FILE *trace, const char *path, int verbose)
{
    char *line = NULL;
    size_t capacity = 0, row = 0;
    int ok = 1;
    ssize_t length;
    while ((length = getline(&line, &capacity, trace)) >= 0) {
        ++row;
        if (memchr(line, '\0', length) || !replay_line(cache, line, verbose)) {
            fprintf(stderr, "%s:%zu: invalid trace record\n", path, row);
            ok = 0;
            break;
        }
        /* printSummary takes signed int counts. */
        if (cache->hits > INT_MAX || cache->misses > INT_MAX) {
            fprintf(stderr, "%s:%zu: summary count exceeds INT_MAX\n", path, row);
            ok = 0;
            break;
        }
    }
    if (ok && (ferror(trace) || !feof(trace))) {
        perror(path);
        ok = 0;
    }
    free(line);
    return ok;
}

int main(int argc, char **argv)
{
    struct cache cache = {.s = -1, .b = -1};
    const char *path = NULL;
    int opt, verbose = 0;

    while ((opt = getopt(argc, argv, "hvs:E:b:t:")) != -1) {
        switch (opt) {
        case 'h': usage(stdout, argv[0]); return EXIT_SUCCESS;
        case 'v': verbose = 1; break;
        case 's': cache.s = option_value(optarg); break;
        case 'E': cache.ways = option_value(optarg); break;
        case 'b': cache.b = option_value(optarg); break;
        case 't': path = optarg; break;
        default: usage(stderr, argv[0]); return EXIT_FAILURE;
        }
    }
    if (!path || optind != argc || cache.ways <= 0 ||
        cache.s < 0 || cache.s >= (int)(sizeof(size_t) * CHAR_BIT) ||
        cache.b < 0 || cache.b >= 64 || cache.s + cache.b > 64) {
        usage(stderr, argv[0]);
        return EXIT_FAILURE;
    }
    cache.sets = (size_t)1 << cache.s;
    if (cache.sets > SIZE_MAX / sizeof(struct line) / cache.ways) {
        fprintf(stderr, "Cache dimensions are too large\n");
        return EXIT_FAILURE;
    }

    FILE *trace = fopen(path, "r");
    if (!trace) {
        perror(path);
        return EXIT_FAILURE;
    }
    cache.lines = calloc(cache.sets * cache.ways, sizeof(struct line));
    if (!cache.lines) {
        perror("cache");
        fclose(trace);
        return EXIT_FAILURE;
    }
    int ok = replay(&cache, trace, path, verbose);
    fclose(trace);
    free(cache.lines);
    if (!ok)
        return EXIT_FAILURE;
    printSummary(cache.hits, cache.misses, cache.evictions);
    return EXIT_SUCCESS;
}
