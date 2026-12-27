/* 
 * trans.c - Matrix transpose B = A^T
 *
 * Each transpose function must have a prototype of the form:
 * void trans(int M, int N, int A[N][M], int B[M][N]);
 *
 * A transpose function is evaluated by counting the number of misses
 * on a 1KB direct mapped cache with a block size of 32 bytes.
 */ 
#include <stdio.h>
#include "cachelab.h"

int is_transpose(int M, int N, int A[N][M], int B[M][N]);

/*
 * One cache block holds eight ints. Read a whole A stripe row before
 * writing B so a conflicting store cannot displace an unfinished load.
 */
static void transpose_stripes(int M, int N, int A[N][M], int B[M][N])
{
    int i, j, k;
    int a, b, c, d, e, f, g, h;

    for (j = 0; j <= M - 8; j += 8) {
        for (i = 0; i < N; ++i) {
            a = A[i][j];
            b = A[i][j + 1];
            c = A[i][j + 2];
            d = A[i][j + 3];
            e = A[i][j + 4];
            f = A[i][j + 5];
            g = A[i][j + 6];
            h = A[i][j + 7];

            B[j][i] = a;
            B[j + 1][i] = b;
            B[j + 2][i] = c;
            B[j + 3][i] = d;
            B[j + 4][i] = e;
            B[j + 5][i] = f;
            B[j + 6][i] = g;
            B[j + 7][i] = h;
        }
    }
    /* The final stripe may be narrower than a block. */
    for (i = 0; i < N; ++i)
        for (k = j; k < M; ++k)
            B[k][i] = A[i][k];
}

/*
 * At width 64, B rows four apart map to the same cache set. Finish
 * each of the first four B rows before moving to its conflicting row.
 */
static void transpose64(int A[64][64], int B[64][64])
{
    int i, j, k;
    int a, b, c, d, e, f, g, h;

    for (i = 0; i < 64; i += 8) {
        for (j = 0; j < 64; j += 8) {
            /* Stage A's upper-right quadrant beside the upper-left. */
            for (k = i; k < i + 4; ++k) {
                a = A[k][j];
                b = A[k][j + 1];
                c = A[k][j + 2];
                d = A[k][j + 3];
                e = A[k][j + 4];
                f = A[k][j + 5];
                g = A[k][j + 6];
                h = A[k][j + 7];

                B[j][k] = a;
                B[j + 1][k] = b;
                B[j + 2][k] = c;
                B[j + 3][k] = d;
                B[j][k + 4] = e;
                B[j + 1][k + 4] = f;
                B[j + 2][k + 4] = g;
                B[j + 3][k + 4] = h;
            }
            /* Replace staged data with A's lower-left, then move it down. */
            for (k = j; k < j + 4; ++k) {
                a = A[i + 4][k];
                b = A[i + 5][k];
                c = A[i + 6][k];
                d = A[i + 7][k];
                e = B[k][i + 4];
                f = B[k][i + 5];
                g = B[k][i + 6];
                h = B[k][i + 7];

                B[k][i + 4] = a;
                B[k][i + 5] = b;
                B[k][i + 6] = c;
                B[k][i + 7] = d;
                B[k + 4][i] = e;
                B[k + 4][i + 1] = f;
                B[k + 4][i + 2] = g;
                B[k + 4][i + 3] = h;
            }
            /* Complete the lower-right quadrant. */
            for (k = i + 4; k < i + 8; ++k) {
                a = A[k][j + 4];
                b = A[k][j + 5];
                c = A[k][j + 6];
                d = A[k][j + 7];

                B[j + 4][k] = a;
                B[j + 5][k] = b;
                B[j + 6][k] = c;
                B[j + 7][k] = d;
            }
        }
    }
}

/* 
 * transpose_submit - This is the solution transpose function that you
 *     will be graded on for Part B of the assignment. Do not change
 *     the description string "Transpose submission", as the driver
 *     searches for that string to identify the transpose function to
 *     be graded. 
 */
char transpose_submit_desc[] = "Transpose submission";
void transpose_submit(int M, int N, int A[N][M], int B[M][N])
{
    if (M == 64 && N == 64)
        transpose64(A, B);
    else
        transpose_stripes(M, N, A, B);
}

/* 
 * You can define additional transpose functions below. We've defined
 * a simple one below to help you get started. 
 */ 

/* 
 * trans - A simple baseline transpose function, not optimized for the cache.
 */
char trans_desc[] = "Simple row-wise scan transpose";
void trans(int M, int N, int A[N][M], int B[M][N])
{
    int i, j, tmp;

    for (i = 0; i < N; i++) {
        for (j = 0; j < M; j++) {
            tmp = A[i][j];
            B[j][i] = tmp;
        }
    }    

}

/*
 * registerFunctions - This function registers your transpose
 *     functions with the driver.  At runtime, the driver will
 *     evaluate each of the registered functions and summarize their
 *     performance. This is a handy way to experiment with different
 *     transpose strategies.
 */
void registerFunctions()
{
    /* Register your solution function */
    registerTransFunction(transpose_submit, transpose_submit_desc); 

    /* Register any additional transpose functions */
    registerTransFunction(trans, trans_desc); 

}

/* 
 * is_transpose - This helper function checks if B is the transpose of
 *     A. You can check the correctness of your transpose by calling
 *     it before returning from the transpose function.
 */
int is_transpose(int M, int N, int A[N][M], int B[M][N])
{
    int i, j;

    for (i = 0; i < N; i++) {
        for (j = 0; j < M; ++j) {
            if (A[i][j] != B[j][i]) {
                return 0;
            }
        }
    }
    return 1;
}

