/* hcc's speed against the C compiler's: each kernel is one run of
 * `kernels <name>`, its result on stdout (which every build must agree
 * on) and its seconds on stderr. See run.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static long fib(long n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static long sieve(long n, int reps) {
    char *c = malloc(n + 1);
    long cnt = 0;
    for (int r = 0; r < reps; r++) {
        memset(c, 0, n + 1);
        cnt = 0;
        for (long i = 2; i <= n; i++) {
            if (!c[i]) {
                cnt++;
                for (long j = i * i; j <= n; j += i) c[j] = 1;
            }
        }
    }
    free(c);
    return cnt;
}

static double nbody(int steps) {
    double x[5] = {0, 1, 2, 3, 4}, y[5] = {0, 1, 0, -1, 0};
    double vx[5] = {0}, vy[5] = {0};
    for (int s = 0; s < steps; s++) {
        for (int i = 0; i < 5; i++) {
            for (int j = 0; j < 5; j++) {
                if (i != j) {
                    double dx = x[j] - x[i], dy = y[j] - y[i];
                    double d2 = dx * dx + dy * dy + 0.01;
                    vx[i] += dx / d2 * 1e-4;
                    vy[i] += dy / d2 * 1e-4;
                }
            }
        }
        for (int i = 0; i < 5; i++) { x[i] += vx[i]; y[i] += vy[i]; }
    }
    return x[0] + y[0];
}

static unsigned fnv(int n) {
    char buf[64];
    unsigned h = 0;
    for (int i = 0; i < n; i++) {
        snprintf(buf, sizeof buf, "key-%d", i);
        unsigned k = 2166136261u;
        for (char *p = buf; *p; p++) { k ^= (unsigned char)*p; k *= 16777619u; }
        h ^= k;
    }
    return h;
}

static void sift(int *a, int k, int n) {
    for (;;) {
        int c = 2 * k + 1;
        if (c >= n) break;
        if (c + 1 < n && a[c + 1] > a[c]) c++;
        if (a[k] >= a[c]) break;
        int t = a[k]; a[k] = a[c]; a[c] = t;
        k = c;
    }
}

static long heapsort_ints(int n) {
    int *a = malloc(n * sizeof(int));
    unsigned r = 1;
    for (int i = 0; i < n; i++) { r = r * 1103515245u + 12345u; a[i] = (int)(r >> 1); }
    for (int i = n / 2 - 1; i >= 0; i--) sift(a, i, n);
    for (int e = n - 1; e > 0; e--) { int t = a[0]; a[0] = a[e]; a[e] = t; sift(a, 0, e); }
    long ok = 1;
    for (int i = 1; i < n; i++) if (a[i - 1] > a[i]) ok = 0;
    long sum = ok;
    for (int i = 0; i < n; i += 997) sum += a[i] & 0xff;
    free(a);
    return sum;
}

/* matrix multiply: loads, stores and float math in a triple loop */
static double matmul(int n, int reps) {
    double *a = malloc(n * n * sizeof(double));
    double *b = malloc(n * n * sizeof(double));
    double *c = malloc(n * n * sizeof(double));
    for (int i = 0; i < n * n; i++) { a[i] = (i % 7) * 0.5; b[i] = (i % 5) * 0.25; }
    double s = 0;
    for (int r = 0; r < reps; r++) {
        for (int i = 0; i < n; i++)
            for (int j = 0; j < n; j++) {
                double t = 0;
                for (int k = 0; k < n; k++) t += a[i * n + k] * b[k * n + j];
                c[i * n + j] = t;
            }
        s += c[(r * 31) % (n * n)];
    }
    free(a); free(b); free(c);
    return s;
}

/* a linked structure and a switch: the shape of an interpreter */
typedef struct Node { int op; long val; struct Node *next; } Node;
static long interp(int n, int reps) {
    Node *nodes = malloc(n * sizeof(Node));
    for (int i = 0; i < n; i++) {
        nodes[i].op = (i * 7) % 6;
        nodes[i].val = i % 13;
        nodes[i].next = i + 1 < n ? &nodes[i + 1] : NULL;
    }
    long acc = 0;
    for (int r = 0; r < reps; r++) {
        for (Node *p = nodes; p; p = p->next) {
            switch (p->op) {
            case 0: acc += p->val; break;
            case 1: acc -= p->val; break;
            case 2: acc ^= p->val << 3; break;
            case 3: acc = acc * 3 + 1; break;
            case 4: acc >>= 1; break;
            default: acc |= p->val; break;
            }
        }
    }
    free(nodes);
    return acc;
}

int main(int argc, char **argv) {
    const char *k = argc > 1 ? argv[1] : "";
    clock_t t = clock();
    if (!strcmp(k, "fib"))         printf("%ld\n", fib(42));
    else if (!strcmp(k, "sieve"))  printf("%ld\n", sieve(50000000, 3));
    else if (!strcmp(k, "nbody"))  printf("%.9f\n", nbody(30000000));
    else if (!strcmp(k, "fnv"))    printf("%u\n", fnv(20000000));
    else if (!strcmp(k, "sort"))   printf("%ld\n", heapsort_ints(2000000));
    else if (!strcmp(k, "matmul")) printf("%.6f\n", matmul(300, 60));
    else if (!strcmp(k, "interp")) printf("%ld\n", interp(1000000, 800));
    else { fprintf(stderr, "kernels fib|sieve|nbody|fnv|sort|matmul|interp\n"); return 2; }
    fprintf(stderr, "%.3f\n", (double)(clock() - t) / CLOCKS_PER_SEC);
    return 0;
}
