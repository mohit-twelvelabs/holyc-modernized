/* Function-scope statics that share a name with each other and with a
 * global: three different objects */
#include <stdio.h>

int n = 100;

int counter_a(void) { static int n; return ++n; }
int counter_b(void) { static int n = 10; n += 2; return n; }
int global_n(void) { return n++; }

int main(void)
{
  counter_a(); counter_a();
  counter_b();
  global_n();
  printf("%d %d %d\n", counter_a(), counter_b(), global_n());
  return 0;
}
