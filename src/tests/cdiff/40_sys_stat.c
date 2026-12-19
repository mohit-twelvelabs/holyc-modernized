/* <sys/stat.h>: struct stat as libc lays it out, and the S_IS* tests
 * (xxHash's command-line helpers stat their files). */
#include <stdio.h>
#include <stddef.h>
#include <sys/stat.h>
int main(void) {
    struct stat sb;
    int r = stat("/", &sb);
    printf("%zu %zu %zu %zu %zu %zu\n", sizeof(struct stat), offsetof(struct stat, st_mode),
           offsetof(struct stat, st_ino), offsetof(struct stat, st_size),
           offsetof(struct stat, st_mtime), offsetof(struct stat, st_blksize));
    printf("%d %d %d %d\n", r, S_ISDIR(sb.st_mode), S_ISREG(sb.st_mode), sb.st_mtime > 0);
    r = stat("/etc/hosts", &sb);
    printf("%d %d %lld\n", r, S_ISREG(sb.st_mode), (long long)sb.st_size > 0);
    return 0;
}
