/* Ends by a signal, as a crash would */
extern "c" I32 raise(I32 sig);

I32 Main()
{
  raise(15);
  return 0;
}
