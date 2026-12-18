#ifndef BAPTIZE_H
#define BAPTIZE_H

#include "aostr.h"
#include "cctrl.h"

/* C made HolyC: print the parsed C file `infile` as a HolyC program */
AoStr *baptize(Cctrl *cc, const char *infile, const char *outfile);

#endif
