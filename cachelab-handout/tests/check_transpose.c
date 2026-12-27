/* Exercise the registered submission using deterministic, nonsymmetric data. */
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "cachelab.h"

extern void registerFunctions(void);
extern trans_func_t func_list[MAX_TRANS_FUNCS];
extern int func_counter;

static int value(int index)
{
    if (index == 0)
        return INT_MIN;
    if (index == 1)
        return INT_MAX;
    return index % 2 ? -index : index;
}

static int check(const trans_func_t *submission, int M, int N)
{
    int A[N][M], B[M][N];
    for (int i = 0; i < N; ++i) {
        for (int j = 0; j < M; ++j) {
            A[i][j] = value(i * M + j);
            B[j][i] = 0;
        }
    }

    submission->func_ptr(M, N, A, B);
    for (int i = 0; i < N; ++i) {
        for (int j = 0; j < M; ++j) {
            int expected = value(i * M + j);
            if (A[i][j] != expected || B[j][i] != expected) {
                fprintf(stderr, "M=%d N=%d: expected A[%d][%d] and B[%d][%d] "
                        "to equal %d, got %d and %d\n",
                        M, N, i, j, j, i, expected, A[i][j], B[j][i]);
                return 0;
            }
        }
    }
    return 1;
}

int main(void)
{
    const trans_func_t *submission = NULL;
    registerFunctions();
    for (int k = 0; k < func_counter; ++k) {
        if (!strcmp(func_list[k].description, "Transpose submission"))
            submission = &func_list[k];
    }
    if (!submission) {
        fprintf(stderr, "Missing registered Transpose submission\n");
        return 1;
    }

    const int shapes[][2] = {{32, 32}, {64, 64}, {61, 67}, {67, 61},
                             {32, 64}, {64, 32}, {1, 256}, {256, 1}, {256, 256}};
    int ok = 1;
    for (size_t i = 0; i < sizeof(shapes) / sizeof(shapes[0]); ++i)
        ok &= check(submission, shapes[i][0], shapes[i][1]);
    if (!ok)
        return 1;

    /* Include thin rectangles and incomplete tiles on both axes. */
    for (int M = 1; M <= 35; ++M)
        for (int N = 1; N <= 35; ++N)
            if (!check(submission, M, N))
                return 1;
    return 0;
}
