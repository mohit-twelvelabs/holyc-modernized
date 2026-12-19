/* ark, the shell's way into Ark (Ark.HC), the package manager of hcc.
 * TempleOS had no main(): a program is the code at its top level, run
 * as it is read. So is this one. */
#include "Ark.HC"

Exit(ArkCmd(argc, argv));
