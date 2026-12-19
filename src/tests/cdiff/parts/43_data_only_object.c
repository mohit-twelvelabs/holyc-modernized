/* Nothing but data: no function at all, like lua's lctype.c and
 * lopcodes.c. Its object must still define every symbol. */
int counter = 5;
const unsigned char table[4] = {1, 2, 3, 4};
const char *greeting = "hello";
static int hidden = 9;
int *hidden_ptr = &hidden;
