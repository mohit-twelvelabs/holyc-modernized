/* hcc-c's sys/types.h and unistd.h against the system's: each
 * typedef's size and signedness, and the constants. */
#include <stdio.h>
#include <sys/types.h>
#include <unistd.h>
#define P(T) printf("%-12s %d %d\n", #T, (int)sizeof(T), (T)-1 < 0)
int main(void) {
    P(ssize_t); P(off_t); P(pid_t); P(uid_t); P(gid_t); P(id_t);
    P(time_t); P(suseconds_t); P(ino_t); P(blksize_t); P(blkcnt_t);
    P(useconds_t); P(mode_t); P(dev_t); P(nlink_t); P(size_t);
    printf("%d %d %d %d\n", SEEK_SET, SEEK_END, STDERR_FILENO, R_OK);
    return 0;
}
