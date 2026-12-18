#include "brothers.h"
static int tilled = 3;
static int offer(void);
int cain_offering(void) { return offer(); }
/* the definition need not repeat `static` */
int offer(void) { return tilled * 10; }
