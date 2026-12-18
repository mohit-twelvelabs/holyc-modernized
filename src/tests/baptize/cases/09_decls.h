#ifndef DECLS_09_H
#define DECLS_09_H
extern const unsigned char shared[];
int pick(int c);
/* a macro shadowing the function, as zlib's gzgetc */
#define pick(c) ((c) + 1000)
#endif
