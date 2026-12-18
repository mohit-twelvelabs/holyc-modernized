/* C99 _Bool: converting any scalar to it gives 0 or 1, on every path
 * a value reaches one: init, assignment, compound, cast, argument,
 * return, aggregate and global initialisers, a store through bool * */
#include <stdio.h>
#include <stdbool.h>
struct F { bool on; int n; };
bool gb = 7; bool garr[2] = {3, 0}; struct F gs = {9, 2};
static bool pick(int v) { return v & 8; }
static int takes(bool b) { return b; }
int main(void) {
    int x = 6; double d = 0.5; char *p = "s";
    _Bool b = x & 2; bool c = x; bool e = d; bool f = p;
    b = x & 4; bool g = 0; g += 3; g |= 4;
    struct F s = {x, 1};
    bool arr[2] = {5, 0};
    bool *bp = &g; *bp = 10;
    printf("%d %d %d %d %d %d %d %d %d %d %d\n", b, c, e, f, g, s.on, arr[0], pick(24), takes(7), (bool)256, (int)(bool)0.0);
    printf("%d %d %d %d %d %d\n", gb, garr[0], gs.on, *bp, (int)sizeof(bool), b == true);
    return 0;
}
