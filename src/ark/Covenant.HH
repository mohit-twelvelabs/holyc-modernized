/* Covenant.HH: what a Covenant.HC may say. Ark runs a Covenant as a
 * HolyC program, after this file, the way TempleOS ran its build scripts:
 *
 *   Name("cjson");
 *   Source("https://github.com/DaveGamble/cJSON.git", "6d9f2443...");
 *   C("cJSON.c");
 *   Test(Mine("test.c"));
 *
 * Each call is written down as a line `key<TAB>value`; when the Covenant
 * ends, CovenantSeal hands the lines to ark (covenant_out, which ark
 * sets, with covenant_dir, the directory holding the Covenant). Lists,
 * such as C or Defines, take several words in one call, or several
 * calls. Being HolyC, a Covenant may decide: `if (cond) Defines("X");`. */

U8 *covenant_said = "";

U0 CovenantSay(U8 *key, U8 *val)
{
  if (!val) val = "";
  for (I64 i = 0; val[i]; i++) {
    if (val[i] == '\n' || val[i] == '\t') {
      "Covenant: %s(\"%s\") holds a tab or a newline\n", key, val;
      Exit(1);
    }
  }
  covenant_said = StrPrint(NULL, "%s%s\t%s\n", covenant_said, key, val);
}

/* The package: its name (letters, digits, - _ .), version, one line */
U0 Name(U8 *name)       { CovenantSay("name", name); }
U0 Version(U8 *version) { CovenantSay("version", version); }
U0 About(U8 *about)     { CovenantSay("about", about); }

/* Where its sources come from: a git URL and the commit to build */
U0 Source(U8 *url, U8 *pin=NULL)
{
  CovenantSay("source", url);
  if (pin) CovenantSay("pin", pin);
}

/* Sources, relative to the source root: C files, each its own object;
 * HolyC files, one unit together; Units, HolyC files each its own
 * object (what ark baptize writes) */
U0 C(U8 *files)     { CovenantSay("c", files); }
U0 HolyC(U8 *files) { CovenantSay("holyc", files); }
U0 Units(U8 *files) { CovenantSay("units", files); }

/* The program ark run and ark judge build, with the sources above */
U0 Test(U8 *file)   { CovenantSay("test", file); }

/* -I directories (default: the source root), -D names, linker words */
U0 Include(U8 *dirs)    { CovenantSay("include", dirs); }
U0 Defines(U8 *names)   { CovenantSay("defines", names); }
U0 CLibs(U8 *libs)      { CovenantSay("clibs", libs); }

/* Packages this one builds on: registry names, or paths to them */
U0 Uses(U8 *packages)   { CovenantSay("uses", packages); }

/* For judge: a sed -E regex blanked in the output (timings), the output
 * a converted package must print (instead of cc's), seconds per run */
U0 Mask(U8 *regex)      { CovenantSay("mask", regex); }
U0 Expect(U8 *file, I64 exit_status=0)
{
  CovenantSay("expect", file);
  CovenantSay("expect_rc", StrPrint(NULL, "%d", exit_status));
}
/* Where the test runs, under the source root, when it reads data files */
U0 RunIn(U8 *dir)       { CovenantSay("run_in", dir); }
U0 Timeout(I64 seconds) { CovenantSay("timeout", StrPrint(NULL, "%d", seconds)); }

/* A file beside the Covenant, rather than in the fetched sources */
U8 *Mine(U8 *file)
{
  return StrPrint(NULL, "%s/%s", covenant_dir, file);
}

U0 CovenantSeal()
{
  if (!FileWrite(covenant_out, covenant_said, StrLen(covenant_said),
                 O_CREAT | O_RDWR | O_TRUNC)) {
    "Covenant: cannot write %s\n", covenant_out;
    Exit(1);
  }
}
