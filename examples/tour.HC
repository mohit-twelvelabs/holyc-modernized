// A short tour of HolyC as hcc speaks it.

class Being
{
  I64 age;
};

// Classes inherit, as in TempleOS.
class Person : Being
{
  U8 *name;
};

// Default arguments, and a call with no arguments needs no ().
U0 Greet(U8 *who = "world")
{
  "Hello, %s!\n", who;
}

I64 Fib(I64 n)
{
  if (n < 2) return n;
  return Fib(n - 1) + Fib(n - 2);
}

U0 Main()
{
  Greet;
  Greet("Terry");

  Person p;
  p.name = "Bob";
  p.age = 0;
  while (p.age < 42) p.age++;
  "%s is %d\n", p.name, p.age;

  // `auto` infers the type; typeof names it at compile time.
  auto f = Fib(20);
  "Fib(20) = %d, a %s\n", f, typeof(f);

  // switch, as in C.
  for (I64 i = 0; i < 4; i++) {
    switch (i) {
      case 0: "zero "; break;
      case 1: case 2: "small "; break;
      default: "big\n";
    }
  }

  // Exceptions.
  try {
    throw('Oops');
  } catch {
    "caught an exception\n";
  }
}

Main;
