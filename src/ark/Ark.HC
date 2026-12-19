/* Ark: the package manager of hcc, written in HolyC.
 *
 * Terry Davis's TempleOS kept everything in one place, compiled from
 * source on demand, and its build scripts were HolyC programs you ran.
 * So are Ark's. The Ark of the Covenant carried the tablets; this Ark
 * carries Covenants, one per package: Covenant.HC, a HolyC program that
 * says where the sources live, at which commit, and what to build:
 *
 *   Name("cjson");
 *   Version("1.7.18");
 *   About("JSON parser in ANSI C");
 *   Source("https://github.com/DaveGamble/cJSON.git",
 *          "6d9f2443ab071f86e5d9b43025a40929ec41c46c");
 *   C("cJSON.c");                 C sources, relative to the source root
 *   Test(Mine("test.c"));         the program judge and run build;
 *                                 Mine() is a file beside the Covenant
 *
 * and HolyC(), Units() (HolyC files compiled one by one, as C files
 * are), Include(), Defines(), Uses() (packages it builds on), CLibs(),
 * Mask() (a sed -E regex blanked in judged output), Expect() (the
 * output a converted package must print), Timeout(). They are defined in
 * Covenant.HH. Lists may be given in one call or several. Ark runs a
 * Covenant it is handed or finds in the registry; a package's own build
 * scripts are never run, only hcc (and cc, to judge hcc against it, and
 * to link the shared library -jit loads).
 *
 * From the shell (the ark command, Shell.HC), or from `hcc -repl` after
 * `#include <ark/Ark.HC>`:
 *
 *   ark list                      ArkList();
 *   ark search <word>             ArkSearch("json");
 *   ark new <name>                ArkNew("name");
 *   ark add <pkg>                 ArkAdd("cjson");  (the project here)
 *   ark install <pkg>             ArkInstall("psalm");  ($ARK_HOME/bin)
 *   ark uninstall <name>          ArkUninstall("psalm");
 *   ark info <pkg>                ArkInfo("cjson");
 *   ark fetch <pkg>               ArkFetch("cjson");
 *   ark build <pkg> [-O] [-o f]   ArkBuild("cjson");
 *   ark run <pkg> [-- args]       ArkRun("cjson");
 *   ark judge <pkg>               ArkJudge("cjson");
 *   ark baptize <pkg> [--judge]   ArkBaptize("cjson");
 *   or any command line: Ark("build cjson -O");
 *
 * <pkg> is a Covenant.HC, a directory holding one, or a name looked up
 * in the registry ($ARK_REGISTRY, else <prefix>/share/ark/covenants).
 *
 * Environment:
 *   ARK_HOME      sources and builds (default $HOME/.ark)
 *   ARK_HCC       the hcc command (default: hcc next to ark, else hcc)
 *   ARK_CC        the reference C compiler for judge (default cc)
 *   ARK_REGISTRY  where named Covenants live */

extern "c" U8 *getenv(U8 *name);
extern "c" U8 *realpath(U8 *path, U8 *resolved);
extern "c" I32 access(U8 *path, I32 mode);
extern "c" I32 fflush(U0 *stream);
extern "c" U8 *strstr(U8 *haystack, U8 *needle);
extern "c" I32 getpid();
extern "c" I32 strncmp(U8 *a, U8 *b, U64 n);

#define ARK_VERSION "0.1.0"

class ArkCovenant
{
  U8 *file;      /* absolute path of the Covenant.HC */
  U8 *dir;       /* directory holding it */
  U8 *name;
  U8 *version;
  U8 *about;
  U8 *source;
  U8 *pin;
  U8 *c;
  U8 *holyc;
  U8 *test;
  U8 *include;
  U8 *clibs;
  U8 *mask;
  U8 *units;     /* HolyC files compiled one by one, like C files */
  U8 *expect;    /* the output the test must print, instead of cc's */
  I64 expect_rc; /* and its exit status */
  U8 *run_in;    /* where judged programs run, under the source root */
  I64 timeout;
  U8 *root;      /* where the sources are: the clone, or dir */
  U8 *defines;   /* -D names, for hcc and cc */
  U8 *uses;      /* the packages it builds on */
  PtrVec *deps;  /* those, and theirs, each once, a package after its own */
  U8 *build;     /* where ark writes */
};

U8 *ark_hcc = NULL;
U8 *ark_cc = NULL;
U8 *ark_home = NULL;
U8 *ark_registry = NULL;
Bool ark_quiet = FALSE;
U8 *ark_prelude = NULL;    /* Covenant.HH */
PtrVec *ark_loaded = NULL; /* every Covenant read, once each */
Bool ark_catching = FALSE;

/* ---- small helpers ---------------------------------------------------- */

U0 ArkDie(U8 *fmt, ...)
{
  U8 *msg = StrPrintJoin(NULL, fmt, argc, argv);
  Write(2, "ark: ", 5);
  Write(2, msg, StrLen(msg));
  Write(2, "\n", 1);
  /* Called from HolyC (the REPL), an error is thrown back to the caller,
   * as in TempleOS; from the ark command, it ends it */
  if (ark_catching) throw('Ark');
  Exit(2);
}

U8 *ArkDup(U8 *s)
{
  I64 len = StrLen(s);
  U8 *d = MAlloc(len + 1);
  MemCpy(d, s, len);
  d[len] = '\0';
  return d;
}

U8 *ArkDupN(U8 *s, I64 len)
{
  U8 *d = MAlloc(len + 1);
  if (len > 0) MemCpy(d, s, len);
  d[len] = '\0';
  return d;
}

/* system(3), with what ark printed so far written out first, so its
 * output and the command's stay in order */
I64 ArkSys(U8 *cmd)
{
  fflush(NULL);
  return System(cmd);
}

Bool ArkIsBlank(U8 ch)
{
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

/* A copy of s without leading and trailing blanks */
U8 *ArkTrim(U8 *s, I64 len)
{
  I64 i = 0;
  while (i < len && ArkIsBlank(s[i])) i++;
  while (len > i && ArkIsBlank(s[len - 1])) len--;
  return ArkDupN(s + i, len - i);
}

Bool ArkExists(U8 *path)
{
  return access(path, 0) == 0;
}

/* `s` in single quotes for /bin/sh */
U8 *ArkQ(U8 *s)
{
  I64 len = StrLen(s), n = 2;
  for (I64 i = 0; i < len; i++) n += (s[i] == '\'') ? 4 : 1;
  U8 *q = MAlloc(n + 1), *p = q;
  *p++ = '\'';
  for (I64 i = 0; i < len; i++) {
    if (s[i] == '\'') {
      *p++ = '\''; *p++ = '\\'; *p++ = '\''; *p++ = '\'';
    } else {
      *p++ = s[i];
    }
  }
  *p++ = '\'';
  *p = '\0';
  return q;
}

/* The words of a space-separated list */
PtrVec *ArkWords(U8 *s)
{
  PtrVec *v = PtrVecNew();
  if (!s) return v;
  I64 i = 0;
  while (s[i]) {
    while (s[i] && ArkIsBlank(s[i])) i++;
    I64 start = i;
    while (s[i] && !ArkIsBlank(s[i])) i++;
    if (i > start) PtrVecPush(v, ArkDupN(s + start, i - start));
  }
  return v;
}

Bool ArkEndsWith(U8 *s, U8 *suffix)
{
  I64 a = StrLen(s), b = StrLen(suffix);
  return a >= b && !StrCmp(s + a - b, suffix);
}

/* Run a shell command, echoing it unless quiet. Returns its exit status
 * as the shell reports it (128+n for a signal). */
I64 ArkSh(U8 *cmd)
{
  if (!ark_quiet) "  $ %s\n", cmd;
  I64 st = ArkSys(cmd);
  if (st & 0x7f) return 128 + (st & 0x7f);
  return (st >> 8) & 0xff;
}

U8 *ArkBasename(U8 *path)
{
  U8 *slash = StrLastOcc(path, "/");
  return slash ? slash + 1 : path;
}

U8 *ArkDirname(U8 *path)
{
  U8 *dir = ArkDup(path);
  U8 *slash = StrLastOcc(dir, "/");
  if (slash) *slash = '\0';
  return dir;
}

U0 ArkMkDirP(U8 *path)
{
  U8 *cmd = StrPrint(NULL, "mkdir -p %s", ArkQ(path));
  if (ArkSys(cmd) != 0) ArkDie("cannot create %s", path);
}

U8 *ArkReadAll(U8 *path)
{
  I64 size = 0;
  U8 *buf = FileRead(path, &size);
  if (!buf) return NULL;
  buf[size] = '\0';
  return buf;
}

U0 ArkWriteAll(U8 *path, U8 *text)
{
  if (!FileWrite(path, text, StrLen(text), O_CREAT | O_RDWR | O_TRUNC))
    ArkDie("cannot write %s", path);
}

/* ---- Covenants -------------------------------------------------------- */

/* A Covenant is a HolyC program, run with Covenant.HH, whose calls
 * (Name, C, Uses, ...) each write a line `key<TAB>value` to a file that
 * ark then reads here. Lists add up; anything else is said once. */
U0 ArkCovenantSet(ArkCovenant *cov, U8 *key, U8 *val)
{
  U8 **slot = NULL;
  Bool list = FALSE;
  if      (!StrCmp(key, "name"))    slot = &cov->name;
  else if (!StrCmp(key, "version")) slot = &cov->version;
  else if (!StrCmp(key, "about"))   slot = &cov->about;
  else if (!StrCmp(key, "source"))  slot = &cov->source;
  else if (!StrCmp(key, "pin"))     slot = &cov->pin;
  else if (!StrCmp(key, "test"))    slot = &cov->test;
  else if (!StrCmp(key, "mask"))    slot = &cov->mask;
  else if (!StrCmp(key, "expect"))  slot = &cov->expect;
  else if (!StrCmp(key, "run_in"))  slot = &cov->run_in;
  else if (!StrCmp(key, "expect_rc")) {
    cov->expect_rc = Atoi(val);
    return;
  } else if (!StrCmp(key, "timeout")) {
    cov->timeout = Atoi(val);
    return;
  } else {
    list = TRUE;
    if      (!StrCmp(key, "c"))       slot = &cov->c;
    else if (!StrCmp(key, "holyc"))   slot = &cov->holyc;
    else if (!StrCmp(key, "units"))   slot = &cov->units;
    else if (!StrCmp(key, "include")) slot = &cov->include;
    else if (!StrCmp(key, "uses"))    slot = &cov->uses;
    else if (!StrCmp(key, "clibs"))   slot = &cov->clibs;
    else if (!StrCmp(key, "defines")) {
      if (StrFirstOcc(val, "="))
        ArkDie("%s: Defines takes names: hcc's -D has no value", cov->file);
      slot = &cov->defines;
    } else {
      ArkDie("%s: ark does not know '%s'", cov->file, key);
    }
  }
  if (list) {
    *slot = *slot ? StrPrint(NULL, "%s %s", *slot, val) : val;
  } else {
    if (*slot) ArkDie("%s: %s is said twice", cov->file, key);
    *slot = val;
  }
}

/* Where a <pkg> argument names a Covenant */
U8 *ArkCovenantFind(U8 *arg)
{
  U8 *path = NULL;
  if (ArkEndsWith(arg, "Covenant.HC") && ArkExists(arg)) {
    path = arg;
  } else {
    U8 *in_dir = StrPrint(NULL, "%s/Covenant.HC", arg);
    if (ArkExists(in_dir)) {
      path = in_dir;
    } else if (ArkEndsWith(arg, ".holy") && !StrFirstOcc(arg, "/")) {
      /* a converted package, which ark baptize wrote */
      U8 *holy = StrPrint(NULL, "%s/holy/%s/Covenant.HC", ark_home,
                          ArkDupN(arg, StrLen(arg) - 5));
      if (ArkExists(holy)) path = holy;
    } else if (ark_registry && !StrFirstOcc(arg, "/")) {
      U8 *in_reg = StrPrint(NULL, "%s/%s/Covenant.HC", ark_registry, arg);
      if (ArkExists(in_reg)) path = in_reg;
    }
  }
  if (!path) ArkDie("no Covenant.HC for '%s' (a file, a directory holding one, "
                    "or a name in %s)", arg,
                    ark_registry ? ark_registry : "the registry");
  U8 *abs = realpath(path, NULL);
  if (!abs) ArkDie("cannot resolve %s", path);
  return abs;
}

/* s as a HolyC string literal */
U8 *ArkHStr(U8 *s)
{
  U8 *out = ArkDup("\"");
  for (I64 i = 0; s[i]; i++) {
    if (s[i] == '"' || s[i] == '\\')
      out = StrPrint(NULL, "%s\\%c", out, s[i]);
    else
      out = StrPrint(NULL, "%s%c", out, s[i]);
  }
  return StrPrint(NULL, "%s\"", out);
}

I64 ark_runs = 0;

/* Run the Covenant; what it said, as `key<TAB>value` lines. What it
 * prints goes to stderr, so it cannot be taken for what it said. */
U8 *ArkCovenantSays(ArkCovenant *cov)
{
  if (!ark_prelude) ArkDie("cannot find Covenant.HH, which Covenants need");
  U8 *tmp = StrPrint(NULL, "%s/tmp", ark_home);
  ArkMkDirP(tmp);
  ark_runs++;
  U8 *stem = StrPrint(NULL, "%s/covenant-%d-%d", tmp, getpid(), ark_runs);
  U8 *runner = StrPrint(NULL, "%s.HC", stem);
  U8 *said = StrPrint(NULL, "%s.said", stem);
  U8 *err = StrPrint(NULL, "%s.err", stem);
  ArkWriteAll(runner, StrPrint(NULL,
    "/* Written by ark to run %s */\n"
    "U8 *covenant_dir = %s;\n"
    "U8 *covenant_out = %s;\n"
    "#include %s\n"
    "#include %s\n"
    "CovenantSeal;\n",
    cov->file, ArkHStr(cov->dir), ArkHStr(said), ArkHStr(ark_prelude),
    ArkHStr(cov->file)));
  I64 st = ArkSys(StrPrint(NULL, "%s -jit %s >&2 2>%s", ark_hcc, ArkQ(runner),
                           ArkQ(err)));
  U8 *why = ArkReadAll(err);
  if (st && why && strstr(why, "HCC_ENABLE_JIT")) {
    /* an hcc without its JIT: build the Covenant and run that */
    U8 *bin = StrPrint(NULL, "%s.bin", stem);
    st = ArkSys(StrPrint(NULL, "%s %s -o %s 2>%s && %s >&2", ark_hcc,
                         ArkQ(runner), ArkQ(bin), ArkQ(err), ArkQ(bin)));
    why = ArkReadAll(err);
    ArkSys(StrPrint(NULL, "rm -f %s", ArkQ(bin)));
  }
  U8 *text = ArkReadAll(said);
  ArkSys(StrPrint(NULL, "rm -f %s %s %s", ArkQ(runner), ArkQ(said), ArkQ(err)));
  if (st || !text) {
    if (why) Write(2, why, StrLen(why));
    ArkDie("%s: the Covenant did not run", cov->file);
  }
  return text;
}

ArkCovenant *ArkCovenantLoad(U8 *arg)
{
  U8 *file = ArkCovenantFind(arg);
  if (!ark_loaded) ark_loaded = PtrVecNew();
  for (I64 i = 0; i < ark_loaded->size; i++) {
    ArkCovenant *seen = ark_loaded->entries[i];
    if (!StrCmp(seen->file, file)) return seen;
  }
  ArkCovenant *cov = CAlloc(sizeof(ArkCovenant));
  cov->file = file;
  cov->dir = ArkDirname(file);
  cov->timeout = 20;

  U8 *line = ArkCovenantSays(cov);
  while (*line) {
    U8 *end = line;
    while (*end && *end != '\n') end++;
    U8 *tab = StrFirstOcc(line, "\t");
    if (!tab || tab > end) ArkDie("%s: unreadable output from Covenant.HH", file);
    ArkCovenantSet(cov, ArkDupN(line, tab - line),
                   ArkDupN(tab + 1, end - tab - 1));
    line = *end ? end + 1 : end;
  }

  if (!cov->name || !cov->name[0]) ArkDie("%s: no Name()", cov->file);
  for (I64 i = 0; cov->name[i]; i++) {
    U8 ch = cov->name[i];
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.'))
      ArkDie("%s: name '%s' may only hold letters, digits, - _ .",
             cov->file, cov->name);
  }
  if (cov->source && !cov->pin)
    ArkDie("%s: a Source needs a pin (a commit), so every build is the same",
           cov->file);
  if (!cov->c && !cov->holyc && !cov->units && !cov->test && !cov->uses)
    ArkDie("%s: nothing to build (no C, HolyC, Units or Test)", cov->file);
  if (cov->timeout <= 0) cov->timeout = 20;

  if (cov->source) {
    cov->root = StrPrint(NULL, "%s/src/%s", ark_home, cov->name);
    cov->build = StrPrint(NULL, "%s/build/%s", ark_home, cov->name);
  } else {
    cov->root = cov->dir;
    cov->build = StrPrint(NULL, "%s/build", cov->dir);
  }
  PtrVecPush(ark_loaded, cov);
  return cov;
}


Bool ArkNamed(PtrVec *covs, U8 *name)
{
  for (I64 i = 0; i < covs->size; i++)
    if (!StrCmp((covs->entries[i])(ArkCovenant *)->name, name)) return TRUE;
  return FALSE;
}

U0 ArkDepsInto(ArkCovenant *cov, PtrVec *out, PtrVec *chain)
{
  PtrVec *names = ArkWords(cov->uses);
  for (I64 i = 0; i < names->size; i++) {
    U8 *n = names->entries[i];
    /* a path is relative to the Covenant using it; else a registry name */
    U8 *arg = n;
    if (StrFirstOcc(n, "/") && n[0] != '/')
      arg = StrPrint(NULL, "%s/%s", cov->dir, n);
    ArkCovenant *d = ArkCovenantLoad(arg);
    if (!StrCmp(d->name, cov->name) || ArkNamed(chain, d->name))
      ArkDie("%s: uses %s, which uses it back", cov->name, d->name);
    if (ArkNamed(out, d->name)) continue;
    PtrVecPush(chain, d);
    ArkDepsInto(d, out, chain);
    Bool ok;
    PtrVecPop(chain, &ok);
    PtrVecPush(out, d);
  }
}

PtrVec *ArkDeps(ArkCovenant *cov)
{
  if (!cov->deps) {
    cov->deps = PtrVecNew();
    PtrVec *chain = PtrVecNew();
    PtrVecPush(chain, cov);
    ArkDepsInto(cov, cov->deps, chain);
  }
  return cov->deps;
}

U0 ArkPushPaths(PtrVec *out, ArkCovenant *cov, U8 *list)
{
  PtrVec *w = ArkWords(list);
  for (I64 i = 0; i < w->size; i++) {
    U8 *f = w->entries[i];
    PtrVecPush(out, f[0] == '/' ? f : StrPrint(NULL, "%s/%s", cov->root, f));
  }
}

/* Every source, as a full path: what it uses (c, holyc), then its own
 * c, holyc and, with_test, its test program */
PtrVec *ArkSources(ArkCovenant *cov, Bool with_test)
{
  PtrVec *all = PtrVecNew();
  PtrVec *deps = ArkDeps(cov);
  for (I64 i = 0; i < deps->size; i++) {
    ArkCovenant *d = deps->entries[i];
    ArkPushPaths(all, d, d->c);
    ArkPushPaths(all, d, d->units);
    ArkPushPaths(all, d, d->holyc);
  }
  ArkPushPaths(all, cov, cov->c);
  ArkPushPaths(all, cov, cov->units);
  ArkPushPaths(all, cov, cov->holyc);
  if (with_test) ArkPushPaths(all, cov, cov->test);
  return all;
}

Bool ArkCovenantAllC(ArkCovenant *cov)
{
  PtrVec *srcs = ArkSources(cov, TRUE);
  for (I64 i = 0; i < srcs->size; i++)
    if (!ArkEndsWith(srcs->entries[i], ".c")) return FALSE;
  return TRUE;
}

/* -I flags of one package */
U8 *ArkOwnIncludes(ArkCovenant *cov)
{
  PtrVec *dirs = ArkWords(cov->include);
  if (dirs->size == 0) return StrPrint(NULL, " -I%s", ArkQ(cov->root));
  U8 *flags = ArkDup("");
  for (I64 i = 0; i < dirs->size; i++) {
    U8 *d = dirs->entries[i];
    U8 *full = d[0] == '/' ? d : StrPrint(NULL, "%s/%s", cov->root, d);
    flags = StrPrint(NULL, "%s -I%s", flags, ArkQ(full));
  }
  return flags;
}

/* -I flags for both compilers: its own, then those of what it uses */
U8 *ArkCovenantIncludes(ArkCovenant *cov)
{
  U8 *flags = ArkOwnIncludes(cov);
  PtrVec *deps = ArkDeps(cov);
  for (I64 i = 0; i < deps->size; i++)
    flags = StrPrint(NULL, "%s%s", flags, ArkOwnIncludes(deps->entries[i]));
  return flags + 1; /* no leading space */
}

/* ---- fetch ------------------------------------------------------------ */

U0 ArkFetchOne(ArkCovenant *cov)
{
  if (!cov->source) return; /* a local project: its sources are here */
  U8 *git = StrPrint(NULL, "%s/.git", cov->root);
  U8 *qroot = ArkQ(cov->root);
  if (!ArkExists(git)) {
    ArkMkDirP(StrPrint(NULL, "%s/src", ark_home));
    if (ArkSh(StrPrint(NULL, "git clone -q %s %s", ArkQ(cov->source), qroot)))
      ArkDie("%s: cannot fetch %s", cov->name, cov->source);
  }
  /* Offline once the pinned commit is here */
  U8 *have = StrPrint(NULL, "git -C %s cat-file -e %s^{commit} 2>/dev/null",
                      qroot, ArkQ(cov->pin));
  if (ArkSys(have) != 0) {
    if (ArkSh(StrPrint(NULL, "git -C %s fetch -q origin", qroot)))
      ArkDie("%s: cannot fetch %s", cov->name, cov->source);
  }
  U8 *at = StrPrint(NULL, "test \"$(git -C %s rev-parse HEAD)\" = "
                    "\"$(git -C %s rev-parse %s^{commit})\"",
                    qroot, qroot, ArkQ(cov->pin));
  if (ArkSys(at) != 0) {
    if (ArkSh(StrPrint(NULL, "git -C %s checkout -q %s", qroot, ArkQ(cov->pin))))
      ArkDie("%s: cannot check out %s", cov->name, cov->pin);
  }
}

U0 ArkFetchPkg(ArkCovenant *cov)
{
  PtrVec *deps = ArkDeps(cov);
  for (I64 i = 0; i < deps->size; i++) ArkFetchOne(deps->entries[i]);
  ArkFetchOne(cov);
}

/* ---- build ------------------------------------------------------------ */

/* hcc compiles one file per run, so a package builds the way C does:
 * every C source its own object (`hcc -c`), linked into the program
 * that hcc compiles last, the main file. HolyC sources are one unit, as
 * in TempleOS: a root that #includes them all is the main file. -jit has
 * no linker: it loads the objects as one shared library. */
class ArkPlan
{
  PtrVec *units;  /* compiled to objects, full paths */
  PtrVec *incs;   /* each unit's own -I flags ("" for none) */
  U8 *main;
  U8 *main_inc;
};

Bool ark_darwin = FALSE;

/* The HolyC files as one unit */
U8 *ArkWriteHolyRoot(ArkCovenant *cov, PtrVec *holy)
{
  ArkMkDirP(cov->build);
  U8 *root = StrPrint(NULL, "%s/%s.ark.HC", cov->build, cov->name);
  U8 *text = StrPrint(NULL, "/* Written by ark from %s */\n", cov->file);
  for (I64 i = 0; i < holy->size; i++)
    text = StrPrint(NULL, "%s#include \"%s\"\n", text, holy->entries[i]);
  ArkWriteAll(root, text);
  return root;
}

U0 ArkCheckSources(ArkCovenant *cov, PtrVec *srcs)
{
  if (srcs->size == 0) ArkDie("%s: no sources to build", cov->name);
  for (I64 i = 0; i < srcs->size; i++) {
    U8 *f = srcs->entries[i];
    if (!ArkExists(f)) ArkDie("%s: no source %s", cov->name, f);
    if (!ArkEndsWith(f, ".c") && !ArkEndsWith(f, ".HC"))
      ArkDie("%s: %s is neither .c nor .HC", cov->name, f);
  }
}

/* -D flags. hcc's -D takes no value. */
U8 *ArkDefines(ArkCovenant *cov)
{
  PtrVec *w = ArkWords(cov->defines);
  U8 *flags = ArkDup("");
  for (I64 i = 0; i < w->size; i++)
    flags = StrPrint(NULL, "%s -D%s", flags, ArkQ(w->entries[i]));
  return flags;
}

/* Every -I of the package and what it uses; -D are per package */
U8 *ArkHccFlags(ArkCovenant *cov)
{
  return ArkCovenantIncludes(cov);
}

U0 ArkPlanAdd(ArkPlan *plan, ArkCovenant *owner, PtrVec *files)
{
  for (I64 i = 0; i < files->size; i++) {
    PtrVecPush(plan->units, files->entries[i]);
    PtrVecPush(plan->incs, ArkDefines(owner));
  }
}

/* Each C file compiled with the defines of the package it belongs to */
/* A package's C files and Units are objects; its HolyC files join the
 * one HolyC unit */
U0 ArkPlanPackage(ArkPlan *plan, PtrVec *holy, ArkCovenant *p, Bool with_test)
{
  PtrVec *objs = PtrVecNew();
  ArkPushPaths(objs, p, p->c);
  ArkPushPaths(objs, p, p->units);
  ArkPushPaths(holy, p, p->holyc);
  if (with_test) {
    PtrVec *t = PtrVecNew();
    ArkPushPaths(t, p, p->test);
    for (I64 i = 0; i < t->size; i++) {
      if (ArkEndsWith(t->entries[i], ".c")) PtrVecPush(objs, t->entries[i]);
      else PtrVecPush(holy, t->entries[i]);
    }
  }
  ArkPlanAdd(plan, p, objs);
}

ArkPlan *ArkPlanBuild(ArkCovenant *cov)
{
  ArkCheckSources(cov, ArkSources(cov, TRUE));
  ArkPlan *plan = CAlloc(sizeof(ArkPlan));
  plan->units = PtrVecNew();
  plan->incs = PtrVecNew();
  PtrVec *holy = PtrVecNew();
  PtrVec *deps = ArkDeps(cov);
  for (I64 i = 0; i < deps->size; i++)
    ArkPlanPackage(plan, holy, deps->entries[i], FALSE);
  ArkPlanPackage(plan, holy, cov, TRUE);

  plan->main_inc = ArkDefines(cov);
  if (holy->size) {
    plan->main = ArkWriteHolyRoot(cov, holy);
  } else {
    /* The last C file, the test program if there is one, is the main */
    if (!plan->units->size) ArkDie("%s: nothing to build", cov->name);
    plan->main = plan->units->entries[plan->units->size - 1];
    plan->main_inc = plan->incs->entries[plan->incs->size - 1];
    Bool ok;
    PtrVecPop(plan->units, &ok);
    PtrVecPop(plan->incs, &ok);
  }
  return plan;
}

/* Compile every unit to <build>/<dir>; the objects, quoted, or NULL when
 * one does not compile (its errors are in err) */
U8 *ArkObjects(ArkCovenant *cov, ArkPlan *plan, Bool opt, U8 *dir, U8 *err)
{
  ArkSys(StrPrint(NULL, "rm -rf %s", ArkQ(dir)));
  ArkMkDirP(dir);
  U8 *objs = ArkDup("");
  for (I64 i = 0; i < plan->units->size; i++) {
    U8 *src = plan->units->entries[i];
    U8 *obj = StrPrint(NULL, "%s/%02d-%s.o", dir, i, ArkBasename(src));
    U8 *cmd = StrPrint(NULL, "%s %s-c -fPIC %s%s %s -o %s%s%s", ark_hcc,
                       opt ? "-O " : "", ArkHccFlags(cov), plan->incs->entries[i],
                       ArkQ(src), ArkQ(obj), err ? " 2>" : "", err ? ArkQ(err) : "");
    if (ArkSh(cmd)) return NULL;
    objs = StrPrint(NULL, "%s%s%s", objs, i ? " " : "", obj);
  }
  return objs;
}

/* -clibs: the objects (or shared library) and the Covenant's own */
U8 *ArkClibsFlag(ArkCovenant *cov, U8 *objs)
{
  U8 *libs = StrPrint(NULL, "%s%s%s", objs ? objs : "",
                      objs && objs[0] && cov->clibs ? " " : "",
                      cov->clibs ? cov->clibs : "");
  if (!libs[0]) return "";
  return StrPrint(NULL, " -clibs=%s", ArkQ(libs));
}

/* The program, linked; FALSE when it does not compile */
Bool ArkLink(ArkCovenant *cov, ArkPlan *plan, Bool opt, U8 *objs, U8 *out, U8 *err)
{
  U8 *cmd = StrPrint(NULL, "%s %s%s%s %s%s -o %s%s%s", ark_hcc,
                     opt ? "-O " : "", ArkHccFlags(cov), plan->main_inc,
                     ArkQ(plan->main), ArkClibsFlag(cov, objs), ArkQ(out),
                     err ? " 2>" : "", err ? ArkQ(err) : "");
  return ArkSh(cmd) == 0;
}

/* The objects as one shared library, for -jit; "" when there are none */
U8 *ArkSharedLib(ArkCovenant *cov, U8 *objs, U8 *dir, U8 *err)
{
  if (!objs[0]) return "";
  U8 *lib = StrPrint(NULL, "%s/lib%s.%s", dir, cov->name,
                     ark_darwin ? "dylib" : "so");
  U8 *cmd = StrPrint(NULL, "%s -shared %s%s -o %s%s%s", ark_cc,
                     ark_darwin ? "-undefined dynamic_lookup " : "", objs,
                     ArkQ(lib), err ? " 2>" : "", err ? ArkQ(err) : "");
  if (ArkSh(cmd)) return NULL;
  return lib;
}

U8 *ArkJitCmd(ArkCovenant *cov, ArkPlan *plan, U8 *lib)
{
  return StrPrint(NULL, "%s -jit %s%s %s%s", ark_hcc, ArkHccFlags(cov),
                  plan->main_inc, ArkQ(plan->main), ArkClibsFlag(cov, lib));
}

U8 *ArkBuildPkg(ArkCovenant *cov, Bool opt, U8 *out)
{
  ArkFetchPkg(cov);
  ArkPlan *plan = ArkPlanBuild(cov);
  if (!out) out = StrPrint(NULL, "%s/%s", cov->build, cov->name);
  U8 *objs = ArkObjects(cov, plan, opt,
                     StrPrint(NULL, "%s/obj%s", cov->build, opt ? "-O" : ""), NULL);
  if (!objs || !ArkLink(cov, plan, opt, objs, out, NULL))
    ArkDie("%s: hcc failed", cov->name);
  return out;
}

/* ---- judge ------------------------------------------------------------ */

/* Run `cmd` in `dir` under the covenant's alarm. stdout, masked, goes to
 * out; stderr to err. Returns the exit status (142 for a timeout). */
I64 ArkObserve(ArkCovenant *cov, U8 *dir, U8 *cmd, U8 *out, U8 *err)
{
  U8 *rc_file = StrPrint(NULL, "%s.rc", out);
  U8 *raw = StrPrint(NULL, "%s.raw", out);
  /* a test that reads its data files runs where they are */
  if (cov->run_in) dir = StrPrint(NULL, "%s/%s", cov->root, cov->run_in);
  U8 *sh = StrPrint(NULL,
    "cd %s && { perl -e 'alarm shift; exec @ARGV' %d %s >%s 2>%s; } 2>/dev/null; "
    "echo $? >%s",
    ArkQ(dir), cov->timeout, cmd, ArkQ(raw), ArkQ(err), ArkQ(rc_file));
  ArkSys(sh);
  if (cov->mask && cov->mask[0]) {
    U8 *re = StrPrint(NULL, "s/%s/N/", cov->mask);
    ArkSys(StrPrint(NULL, "sed -E %s %s >%s", ArkQ(re), ArkQ(raw), ArkQ(out)));
  } else {
    ArkSys(StrPrint(NULL, "cp %s %s", ArkQ(raw), ArkQ(out)));
  }
  U8 *rc = ArkReadAll(rc_file);
  if (!rc) return -1;
  return Atoi(rc);
}

Bool ArkSameFile(U8 *a, U8 *b)
{
  return ArkSys(StrPrint(NULL, "cmp -s %s %s", ArkQ(a), ArkQ(b))) == 0;
}

I64 ArkLines(U8 *path)
{
  U8 *text = ArkReadAll(path);
  if (!text) return 0;
  I64 n = 0;
  for (I64 i = 0; text[i]; i++) if (text[i] == '\n') n++;
  return n;
}

U0 ArkShowErrors(U8 *err)
{
  ArkSys(StrPrint(NULL,
    "sed 's/\\x1b\\[[0-9;]*m//g' %s | grep -m3 -A3 -E 'rror|ERROR' | head -8",
    ArkQ(err)));
}

/* What cc's build of every C source does: writes <work>/want, returns
 * the exit status, or -1 when cc rejects it */
I64 ArkReference(ArkCovenant *cov, U8 *work, U8 *want, U8 *extra)
{
  U8 *ref = StrPrint(NULL, "%s/ref", work);
  U8 *err = StrPrint(NULL, "%s/ref.err", work);
  U8 *libs = cov->clibs && cov->clibs[0] ? cov->clibs : "-lm";
  ArkPlan *plan = ArkPlanBuild(cov);
  U8 *dir = StrPrint(NULL, "%s/obj-ref", work);
  ArkMkDirP(dir);
  U8 *objs = ArkDup("");
  Bool ok = TRUE;
  for (I64 i = 0; ok && i <= plan->units->size; i++) {
    Bool last = i == plan->units->size;
    U8 *src = last ? plan->main : plan->units->entries[i];
    U8 *flags = last ? plan->main_inc : plan->incs->entries[i];
    U8 *obj = StrPrint(NULL, "%s/%02d-%s.o", dir, i, ArkBasename(src));
    U8 *cmd = StrPrint(NULL, "%s -w -c %s%s%s %s -o %s 2>%s", ark_cc, extra,
                       ArkCovenantIncludes(cov), flags, ArkQ(src), ArkQ(obj), ArkQ(err));
    ok = ArkSys(cmd) == 0;
    objs = StrPrint(NULL, "%s %s", objs, ArkQ(obj));
  }
  if (ok)
    ok = ArkSys(StrPrint(NULL, "%s%s -o %s %s 2>%s", ark_cc, objs, ArkQ(ref),
                      libs, ArkQ(err))) == 0;
  if (!ok) {
    "FAIL %s: the C compiler rejects it\n", cov->name;
    ArkSys(StrPrint(NULL, "head -3 %s", ArkQ(err)));
    return -1;
  }
  return ArkObserve(cov, work, ArkQ(ref), want, StrPrint(NULL, "%s/ref.run.err", work));
}

/* Build `plan` with hcc and run it three ways; each must match want and
 * wrc. AOT first: a compile error and a crash are then told apart. */
Bool ArkAgree(ArkCovenant *cov, U8 *work, ArkPlan *plan, U8 *want, I64 wrc, U8 *what)
{
  U8 *got = StrPrint(NULL, "%s/got", work);
  U8 *err = StrPrint(NULL, "%s/err", work);
  U8 *bin = StrPrint(NULL, "%s/bin", work);
  U8 *modes[3];
  modes[0] = "aot"; modes[1] = "O"; modes[2] = "jit";
  Bool ok = TRUE;
  for (I64 m = 0; m < 3; m++) {
    U8 *mode = modes[m];
    Bool opt = !StrCmp(mode, "O");
    I64 rc;
    U8 *objs = ArkObjects(cov, plan, opt,
                       StrPrint(NULL, "%s/obj-%s", work, mode), err);
    U8 *lib = NULL;
    Bool built = objs != NULL;
    if (built && !StrCmp(mode, "jit")) {
      lib = ArkSharedLib(cov, objs, StrPrint(NULL, "%s/obj-%s", work, mode), err);
      built = lib != NULL;
    } else if (built) {
      built = ArkLink(cov, plan, opt, objs, bin, err);
    }
    if (!built) {
      "FAIL %s%s [%s]: hcc cannot compile it\n", cov->name, what, mode;
      ArkShowErrors(err);
      ok = FALSE;
      continue;
    }
    if (lib) rc = ArkObserve(cov, work, ArkJitCmd(cov, plan, lib), got, err);
    else rc = ArkObserve(cov, work, ArkQ(bin), got, StrPrint(NULL, "%s/run.err", work));
    if (rc != wrc || !ArkSameFile(want, got)) {
      "FAIL %s%s [%s] exit %d, want %d\n", cov->name, what, mode, rc, wrc;
      ArkShowErrors(err);
      ArkSys(StrPrint(NULL, "diff %s %s | head -6", ArkQ(want), ArkQ(got)));
      ok = FALSE;
    }
  }
  return ok;
}

U8 *ArkWorkDir(ArkCovenant *cov, U8 *kind)
{
  U8 *work = StrPrint(NULL, "%s/%s", cov->build, kind);
  ArkSys(StrPrint(NULL, "rm -rf %s", ArkQ(work)));
  ArkMkDirP(work);
  return work;
}

/* A baptized package has no C to judge it against: it carries the output
 * cc's build gave (Expect), and must print that */
Bool ArkJudgeExpect(ArkCovenant *cov)
{
  if (!cov->test) ArkDie("%s: judge needs a test program", cov->name);
  U8 *want = cov->expect[0] == '/' ? cov->expect
             : StrPrint(NULL, "%s/%s", cov->root, cov->expect);
  if (!ArkExists(want)) ArkDie("%s: no %s", cov->name, want);
  Bool quiet = ark_quiet;
  ark_quiet = TRUE;
  U8 *work = ArkWorkDir(cov, "judge");
  Bool ok = ArkAgree(cov, work, ArkPlanBuild(cov), want, cov->expect_rc, "");
  ark_quiet = quiet;
  if (ok) "ok   %s (%d lines of output, as expected)\n", cov->name, ArkLines(want);
  return ok;
}

Bool ArkJudgePkg(ArkCovenant *cov)
{
  if (cov->expect) return ArkJudgeExpect(cov);
  if (!ArkCovenantAllC(cov)) ArkDie("%s: judge needs C sources only", cov->name);
  if (!cov->test) ArkDie("%s: judge needs a test program", cov->name);
  ArkFetchPkg(cov);
  Bool quiet = ark_quiet;
  ark_quiet = TRUE;
  U8 *work = ArkWorkDir(cov, "judge");
  U8 *want = StrPrint(NULL, "%s/want", work);
  I64 wrc = ArkReference(cov, work, want, "");
  Bool ok = wrc >= 0 && ArkAgree(cov, work, ArkPlanBuild(cov), want, wrc, "");
  ark_quiet = quiet;
  if (ok) "ok   %s (%d lines of output agree)\n", cov->name, ArkLines(want);
  return ok;
}

/* ---- baptize ---------------------------------------------------------- */

/* Every C source becomes its own HolyC file in <build>/holy, built the
 * same way: each an object, the last (the test program) the main file.
 * A HolyC file keeps its C file's #include "..." lines, so it is
 * compiled with -I of that file's directory. */
Bool ArkBaptizeInto(ArkCovenant *cov, PtrVec *csrcs, ArkPlan *plan, U8 *want,
                    I64 wrc, U8 *into);

Bool ArkBaptizePkg(ArkCovenant *cov, Bool judge, U8 *into=NULL)
{
  if (!ArkCovenantAllC(cov)) ArkDie("%s: baptize needs C sources", cov->name);
  if (into) {
    judge = TRUE;   /* only what agrees with cc is written */
    if (cov->uses)
      ArkDie("%s: baptize --into takes a package that uses no other", cov->name);
    if (!cov->test) ArkDie("%s: baptize --into needs a test program", cov->name);
  }
  ArkFetchPkg(cov);
  Bool quiet = ark_quiet;
  ark_quiet = judge;
  ArkPlan *cplan = ArkPlanBuild(cov);
  PtrVec *srcs = PtrVecNew(), *defs = PtrVecNew();
  for (I64 i = 0; i < cplan->units->size; i++) {
    PtrVecPush(srcs, cplan->units->entries[i]);
    PtrVecPush(defs, cplan->incs->entries[i]);
  }
  PtrVecPush(srcs, cplan->main);
  PtrVecPush(defs, cplan->main_inc);
  U8 *holy_dir = StrPrint(NULL, "%s/holy", cov->build);
  ArkSys(StrPrint(NULL, "rm -rf %s", ArkQ(holy_dir)));
  ArkMkDirP(holy_dir);
  U8 *err = StrPrint(NULL, "%s/baptize.err", cov->build);
  ArkPlan *plan = CAlloc(sizeof(ArkPlan));
  plan->units = PtrVecNew();
  plan->incs = PtrVecNew();
  for (I64 i = 0; i < srcs->size; i++) {
    U8 *src = srcs->entries[i];
    U8 *base = ArkBasename(src);
    U8 *holy = StrPrint(NULL, "%s/%02d-%s", holy_dir, i,
                        ArkDupN(base, StrLen(base) - 2));
    holy = StrPrint(NULL, "%s.HC", holy);
    U8 *inc = StrPrint(NULL, " -I%s%s", ArkQ(ArkDirname(src)), defs->entries[i]);
    U8 *cmd = StrPrint(NULL, "%s -baptize %s%s %s -o %s 2>%s", ark_hcc,
                       ArkHccFlags(cov), inc, ArkQ(src), ArkQ(holy), ArkQ(err));
    if (ArkSh(cmd)) {
      "FAIL %s: baptize %s: ", cov->name, base;
      ArkSys(StrPrint(NULL, "head -c 300 %s", ArkQ(err)));
      "\n";
      ark_quiet = quiet;
      return FALSE;
    }
    if (i < srcs->size - 1) {
      PtrVecPush(plan->units, holy);
      PtrVecPush(plan->incs, inc);
    } else {
      plan->main = holy;
      plan->main_inc = inc;
    }
  }
  if (!judge) {
    ark_quiet = quiet;
    "baptized %s: %d HolyC files in %s\n", cov->name, srcs->size, holy_dir;
    return TRUE;
  }

  U8 *work = ArkWorkDir(cov, "baptize");
  U8 *want = StrPrint(NULL, "%s/want", work);
  I64 wrc = ArkReference(cov, work, want,
                      "-Wno-parentheses -include stdio.h -include stdlib.h "
                      "-include string.h ");
  Bool ok = wrc >= 0 && ArkAgree(cov, work, plan, want, wrc, " (baptized)");
  ark_quiet = quiet;
  if (ok) "ok   %s baptized (%d lines of output agree)\n", cov->name, ArkLines(want);
  if (ok && into) ok = ArkBaptizeInto(cov, srcs, plan, want, wrc, into);
  return ok;
}

/* path relative to root: "" for root itself, NULL when not under it */
U8 *ArkUnder(U8 *path, U8 *root)
{
  I64 n = StrLen(root);
  if (!StrCmp(path, root)) return "";
  if (!strncmp(path, root, n) && path[n] == '/') return path + n + 1;
  return NULL;
}

U0 ArkCopy(U8 *from, U8 *to)
{
  if (ArkSys(StrPrint(NULL, "cp %s %s", ArkQ(from), ArkQ(to))))
    ArkDie("cannot copy %s", from);
}

/* The baptized HolyC as a package of its own, which needs no C file:
 *   Covenant.HC       Units (the library), Test, Include, Expect
 *   src/NN-x.HC       the HolyC, with the C macros it needs beside it
 *   include/          the headers, laid out as in the sources
 *   expect.txt        what cc's build printed; the package must too
 *   LICENSE...        the upstream licence files
 * It is judged at once, against expect.txt. */
Bool ArkBaptizeInto(ArkCovenant *cov, PtrVec *csrcs, ArkPlan *plan, U8 *want,
                    I64 wrc, U8 *into)
{
  U8 *mark = StrPrint(NULL, "%s/.ark-baptized", into);
  if (ArkExists(into)) {
    if (!ArkExists(mark))
      ArkDie("%s exists, and ark did not write it: not touching it", into);
    ArkSys(StrPrint(NULL, "rm -rf %s", ArkQ(into)));
  }
  U8 *src_dir = StrPrint(NULL, "%s/src", into);
  U8 *inc_dir = StrPrint(NULL, "%s/include", into);
  ArkMkDirP(src_dir);
  ArkMkDirP(inc_dir);

  /* the HolyC, each file with the C macros it keeps (x.baptize.h) */
  U8 *units = ArkDup("");
  PtrVec *holy = PtrVecNew();
  for (I64 i = 0; i < plan->units->size; i++) PtrVecPush(holy, plan->units->entries[i]);
  PtrVecPush(holy, plan->main);
  for (I64 i = 0; i < holy->size; i++) {
    U8 *f = holy->entries[i];
    ArkCopy(f, src_dir);
    U8 *side = StrPrint(NULL, "%s.baptize.h", ArkDupN(f, StrLen(f) - 3));
    if (ArkExists(side)) ArkCopy(side, src_dir);
    if (i < holy->size - 1)
      units = StrPrint(NULL, "%s%ssrc/%s", units, i ? " " : "", ArkBasename(f));
  }
  U8 *test = StrPrint(NULL, "src/%s", ArkBasename(plan->main));

  /* the files the C includes (cc -MM says which), as they lie under
   * the source root: headers, and any other file a source #includes,
   * like utf8proc's tables in utf8proc_data.c - a compiled source too:
   * lz4hc.c includes lz4.c for its definitions. A rule's own source
   * (`x.c` of `x.o:`) is not: that C is what the package replaces */
  U8 *deps = StrPrint(NULL, "%s/deps", into);
  for (I64 i = 0; i < csrcs->size; i++) {
    if (ArkSys(StrPrint(NULL, "%s -MM %s%s %s >>%s 2>/dev/null", ark_cc,
                        ArkCovenantIncludes(cov), ArkDefines(cov),
                        ArkQ(csrcs->entries[i]), ArkQ(deps))))
      ArkDie("%s: cc cannot list the headers of %s", cov->name, csrcs->entries[i]);
  }
  PtrVec *words = ArkWords(ArkReadAll(deps));
  ArkSys(StrPrint(NULL, "rm -f %s", ArkQ(deps)));
  U8 *hdrs = ArkDup("");
  U8 *own_src = NULL;
  for (I64 i = 0; i < words->size; i++) {
    U8 *w = words->entries[i];
    if (ArkEndsWith(w, ".o:")) {
      own_src = StrPrint(NULL, "%sc", ArkDupN(w, StrLen(w) - 2));
      continue;
    }
    if (!StrCmp(w, "\\")) continue;
    if (own_src && !StrCmp(ArkBasename(w), own_src)) { own_src = NULL; continue; }
    U8 *abs = realpath(w, NULL);
    if (!abs) continue;
    U8 *rel = ArkUnder(abs, cov->root);
    if (rel && !strstr(StrPrint(NULL, " %s ", hdrs), StrPrint(NULL, " %s ", ArkQ(rel))))
      hdrs = StrPrint(NULL, "%s %s", hdrs, ArkQ(rel));
  }
  if (hdrs[0] && ArkSys(StrPrint(NULL, "cd %s && tar -cf - %s | (cd %s && tar -xf -)",
                                 ArkQ(cov->root), hdrs, ArkQ(inc_dir))))
    ArkDie("%s: cannot copy its headers", cov->name);

  /* -I: the directories the C was compiled with, now under include/ */
  PtrVec *dirs = ArkWords(cov->include);
  for (I64 i = 0; i < dirs->size; i++) {
    U8 *d = dirs->entries[i];
    if (d[0] != '/') dirs->entries[i] = StrPrint(NULL, "%s/%s", cov->root, d);
  }
  if (!dirs->size) PtrVecPush(dirs, cov->root);
  for (I64 i = 0; i < csrcs->size; i++) PtrVecPush(dirs, ArkDirname(csrcs->entries[i]));
  U8 *incs = ArkDup("");
  I64 outside = 0;
  for (I64 i = 0; i < dirs->size; i++) {
    U8 *d = dirs->entries[i];
    U8 *rel = ArkUnder(d, cov->root);
    U8 *inc;
    if (rel) {
      inc = rel[0] ? StrPrint(NULL, "include/%s", rel) : "include";
    } else {
      /* beside the Covenant (Mine): its headers get a directory */
      inc = StrPrint(NULL, "include/_mine%d", outside++);
      ArkMkDirP(StrPrint(NULL, "%s/%s", into, inc));
      ArkSys(StrPrint(NULL, "cp %s/*.h %s/%s 2>/dev/null", ArkQ(d), ArkQ(into), inc));
    }
    /* made even with no header in it: `#include "../x.h"` goes through it */
    ArkMkDirP(StrPrint(NULL, "%s/%s", into, inc));
    if (!strstr(StrPrint(NULL, " %s ", incs), StrPrint(NULL, " %s ", inc)))
      incs = StrPrint(NULL, "%s%s%s", incs, incs[0] ? " " : "", inc);
  }

  /* the licence travels with the code */
  ArkSys(StrPrint(NULL,
    "cd %s && for f in LICENSE* LICENCE* COPYING* UNLICENSE*; do "
    "[ -f \"$f\" ] && cp \"$f\" %s/; done; true", ArkQ(cov->root), ArkQ(into)));
  ArkCopy(want, StrPrint(NULL, "%s/expect.txt", into));
  if (cov->run_in) {
    /* the data the test reads, where it reads it: not the C, which the
     * package has replaced, nor the repository's history */
    U8 *to = StrPrint(NULL, "%s/%s", into, cov->run_in);
    ArkMkDirP(to);
    if (ArkSys(StrPrint(NULL, "cd %s && tar -cf - --exclude='*.c' "
                        "--exclude=.git --exclude=.github . | "
                        "(cd %s && tar -xf -)", ArkQ(StrPrint(NULL, "%s/%s",
                        cov->root, cov->run_in)), ArkQ(to))))
      ArkDie("%s: cannot copy %s", cov->name, cov->run_in);
  }

  U8 *text = StrPrint(NULL,
    "// %s in HolyC: its C baptized by `ark baptize --into`, and judged\n"
    "// against cc's build first; that build printed expect.txt.\n",
    cov->name);
  if (cov->source)
    text = StrPrint(NULL, "%s// From %s at %s; its licence is beside this.\n",
                    text, cov->source, cov->pin);
  text = StrPrint(NULL, "%sName(%s);\n", text,
                  ArkHStr(StrPrint(NULL, "%s.holy", cov->name)));
  if (cov->version) text = StrPrint(NULL, "%sVersion(%s);\n", text, ArkHStr(cov->version));
  text = StrPrint(NULL, "%sAbout(%s);\n", text, ArkHStr(StrPrint(NULL, "%s, in HolyC",
                  cov->about ? cov->about : cov->name)));
  if (units[0]) text = StrPrint(NULL, "%sUnits(%s);\n", text, ArkHStr(units));
  text = StrPrint(NULL, "%sTest(%s);\n", text, ArkHStr(test));
  text = StrPrint(NULL, "%sInclude(%s);\n", text, ArkHStr(incs));
  if (cov->defines) text = StrPrint(NULL, "%sDefines(%s);\n", text, ArkHStr(cov->defines));
  if (cov->clibs) text = StrPrint(NULL, "%sCLibs(%s);\n", text, ArkHStr(cov->clibs));
  if (cov->mask) text = StrPrint(NULL, "%sMask(%s);\n", text, ArkHStr(cov->mask));
  if (cov->run_in) text = StrPrint(NULL, "%sRunIn(%s);\n", text, ArkHStr(cov->run_in));
  if (cov->timeout != 20) text = StrPrint(NULL, "%sTimeout(%d);\n", text, cov->timeout);
  text = StrPrint(NULL, "%sExpect(\"expect.txt\", %d);\n", text, wrc);
  ArkWriteAll(StrPrint(NULL, "%s/Covenant.HC", into), text);
  ArkWriteAll(mark, "written by ark baptize --into\n");

  "wrote %s\n", into;
  return ArkJudgePkg(ArkCovenantLoad(into));
}

/* ---- new, info, run --------------------------------------------------- */

U0 ArkNewPkg(U8 *name)
{
  if (ArkExists(name)) ArkDie("%s already exists", name);
  ArkMkDirP(name);
  ArkWriteAll(StrPrint(NULL, "%s/Covenant.HC", name), StrPrint(NULL,
    "// Built by `ark build %s`, run by `ark run %s`\n"
    "Name(\"%s\");\n"
    "Version(\"0.1.0\");\n"
    "HolyC(\"Main.HC\");\n", name, name, name));
  ArkWriteAll(StrPrint(NULL, "%s/Main.HC", name), StrPrint(NULL,
    "/* %s: as in TempleOS, the program is the code at the top level */\n"
    "\n"
    "\"In the beginning was the Word, and the Word was %s.\\n\";\n",
    name, name));
  "created %s/Covenant.HC and %s/Main.HC\n", name, name;
}

U0 ArkInfoPkg(ArkCovenant *cov)
{
  "name     %s\n", cov->name;
  if (cov->version) "version  %s\n", cov->version;
  if (cov->about)   "about    %s\n", cov->about;
  "covenant %s\n", cov->file;
  if (cov->source)  "source   %s @ %s\n", cov->source, cov->pin;
  "root     %s%s\n", cov->root, ArkExists(cov->root) ? "" : " (not fetched)";
  if (cov->c)       "c        %s\n", cov->c;
  if (cov->holyc)   "holyc    %s\n", cov->holyc;
  if (cov->units)   "units    %s\n", cov->units;
  if (cov->test)    "test     %s\n", cov->test;
  if (cov->uses)    "uses     %s\n", cov->uses;
  if (cov->defines) "defines  %s\n", cov->defines;
  if (cov->expect)  "expect   %s (exit %d)\n", cov->expect, cov->expect_rc;
  if (cov->run_in)  "run in   %s\n", cov->run_in;
  "build    %s\n", cov->build;
}

I64 ArkRunPkg(ArkCovenant *cov, I64 argc, U8 **argv, I64 first)
{
  ArkFetchPkg(cov);
  ArkPlan *plan = ArkPlanBuild(cov);
  U8 *dir = StrPrint(NULL, "%s/obj-jit", cov->build);
  U8 *objs = ArkObjects(cov, plan, FALSE, dir, NULL);
  U8 *lib = objs ? ArkSharedLib(cov, objs, dir, NULL) : NULL;
  if (!lib) ArkDie("%s: hcc failed", cov->name);
  U8 *cmd = ArkJitCmd(cov, plan, lib);
  for (I64 i = first; i < argc; i++)
    cmd = StrPrint(NULL, "%s %s", cmd, ArkQ(argv[i]));
  Bool quiet = ark_quiet;
  ark_quiet = TRUE;
  I64 rc = ArkSh(cmd);
  ark_quiet = quiet;
  return rc;
}

/* ---- the package manager -------------------------------------------- */

/* The entries of a directory */
PtrVec *ArkDirNames(U8 *dir)
{
  if (!dir || !ArkExists(dir)) return PtrVecNew();
  U8 *tmp = StrPrint(NULL, "%s/tmp", ark_home);
  ArkMkDirP(tmp);
  U8 *list = StrPrint(NULL, "%s/ls-%d", tmp, getpid());
  ArkSys(StrPrint(NULL, "ls %s >%s 2>/dev/null", ArkQ(dir), ArkQ(list)));
  U8 *text = ArkReadAll(list);
  ArkSys(StrPrint(NULL, "rm -f %s", ArkQ(list)));
  return ArkWords(text);
}

Bool ArkMatches(ArkCovenant *cov, U8 *word)
{
  if (!word) return TRUE;
  return strstr(cov->name, word) || (cov->about && strstr(cov->about, word));
}

U0 ArkListLine(ArkCovenant *cov)
{
  "%-16s %-8s %s\n", cov->name, cov->version ? cov->version : "",
    cov->about ? cov->about : "";
}

/* Every package Ark can name, the registry's and those baptized; with a
 * word, those whose name or About holds it */
U0 ArkListPkgs(U8 *word)
{
  I64 n = 0;
  PtrVec *names = ArkDirNames(ark_registry);
  for (I64 i = 0; i < names->size; i++) {
    U8 *f = StrPrint(NULL, "%s/%s/Covenant.HC", ark_registry, names->entries[i]);
    if (!ArkExists(f)) continue;
    ArkCovenant *cov = ArkCovenantLoad(f);
    if (ArkMatches(cov, word)) { ArkListLine(cov); n++; }
  }
  U8 *holy_dir = StrPrint(NULL, "%s/holy", ark_home);
  names = ArkDirNames(holy_dir);
  for (I64 i = 0; i < names->size; i++) {
    U8 *f = StrPrint(NULL, "%s/%s/Covenant.HC", holy_dir, names->entries[i]);
    if (!ArkExists(f)) continue;
    ArkCovenant *cov = ArkCovenantLoad(f);
    if (ArkMatches(cov, word)) { ArkListLine(cov); n++; }
  }
  if (!n) {
    if (word) "no package matches '%s'\n", word;
    else "no packages in %s\n", ark_registry ? ark_registry : "the registry";
  }
}

/* The project in `dir` uses pkg from now on: a line in its Covenant */
U0 ArkAddPkg(U8 *dir, U8 *pkg)
{
  ArkCovenant *dep = ArkCovenantLoad(pkg);   /* it must be there */
  ArkCovenant *cov = ArkCovenantLoad(dir);
  PtrVec *uses = ArkWords(cov->uses);
  for (I64 i = 0; i < uses->size; i++)
    if (!StrCmp(uses->entries[i], pkg))
      ArkDie("%s already uses %s", cov->name, pkg);
  if (!StrCmp(dep->file, cov->file)) ArkDie("%s cannot use itself", cov->name);
  U8 *text = ArkReadAll(cov->file);
  I64 len = StrLen(text);
  ArkWriteAll(cov->file, StrPrint(NULL, "%s%sUses(%s);\n", text,
              len && text[len - 1] != '\n' ? "\n" : "", ArkHStr(pkg)));
  cov->uses = cov->uses ? StrPrint(NULL, "%s %s", cov->uses, pkg) : pkg;
  "%s now uses %s %s\n", cov->name, dep->name, dep->version ? dep->version : "";
}

/* Its program, built with -O, into $ARK_HOME/bin */
U8 *ArkInstallPkg(ArkCovenant *cov)
{
  U8 *bin = StrPrint(NULL, "%s/bin", ark_home);
  ArkMkDirP(bin);
  U8 *out = ArkBuildPkg(cov, TRUE, StrPrint(NULL, "%s/%s", bin, cov->name));
  "installed %s\n", out;
  U8 *path = getenv("PATH");
  if (!path || !strstr(path, bin))
    "put %s on $PATH to run it as `%s`\n", bin, cov->name;
  return out;
}

U0 ArkUninstallPkg(U8 *name)
{
  U8 *out = StrPrint(NULL, "%s/bin/%s", ark_home, name);
  if (!ArkExists(out)) ArkDie("%s is not installed (no %s)", name, out);
  ArkSys(StrPrint(NULL, "rm -f %s", ArkQ(out)));
  "uninstalled %s\n", name;
}

/* ---- main ------------------------------------------------------------- */

U0 ArkUsage()
{
  "ark %s - the package manager of hcc\n"
  "\n"
  "  ark list                    every package it can name\n"
  "  ark search <word>           those whose name or About holds it\n"
  "  ark new <name>              start a HolyC project\n"
  "  ark add <pkg>...            the project here uses it from now on\n"
  "  ark install <pkg>           build its program into $ARK_HOME/bin\n"
  "  ark uninstall <name>        and take it out again\n"
  "  ark info <pkg>              show a Covenant\n"
  "  ark fetch <pkg>             fetch its source at the pinned commit\n"
  "  ark build <pkg> [-O] [-o f] compile it with hcc\n"
  "  ark run <pkg> [-- args]     run it under hcc -jit\n"
  "  ark judge <pkg>...          cc vs hcc (-jit, AOT, -O) must agree\n"
  "  ark baptize <pkg>... [--judge]\n"
  "                              convert its C to HolyC, a file each\n"
  "                              (and judge that as above)\n"
  "  ark baptize <pkg>... --into[=dir]\n"
  "                              and, if it agrees, write it as a HolyC\n"
  "                              package, <name>.holy (default\n"
  "                              $ARK_HOME/holy/<name>), judged alone\n"
  "\n"
  "<pkg>: a Covenant.HC, a directory holding one, a registry name, or\n"
  "<name>.holy, a package ark baptize --into wrote.\n",
  ARK_VERSION;
}

U8 *ArkEnvOr(U8 *name, U8 *fallback)
{
  U8 *v = getenv(name);
  if (v && v[0]) return v;
  return fallback;
}

/* Run as a bare `ark`, the shell found it on $PATH: find it the same way */
U8 *ArkOnPath(U8 *name)
{
  U8 *path = getenv("PATH");
  if (!path) return NULL;
  U8 *p = path;
  while (TRUE) {
    U8 *end = StrFirstOcc(p, ":");
    I64 len = end ? end - p : StrLen(p);
    U8 *dir = len ? ArkDupN(p, len) : ".";
    U8 *cand = StrPrint(NULL, "%s/%s", dir, name);
    if (access(cand, 1) == 0) return cand;   /* X_OK */
    if (!end) break;
    p = end + 1;
  }
  return NULL;
}

/* Where ark lives decides the hcc beside it, the registry and Covenant.HH.
 * From the shell, argv[0] says; from HolyC (argv0 NULL), this file's own
 * place, <prefix>/include/ark/Ark.HC once installed. */
U0 ArkSetup(U8 *argv0)
{
  U8 *self_dir = NULL;
  U8 *here = ArkDirname(__FILE__);
  if (argv0) {
    if (!StrFirstOcc(argv0, "/")) argv0 = ArkOnPath(argv0);
    U8 *self = argv0 ? realpath(argv0, NULL) : NULL;
    if (self) self_dir = ArkDirname(self);
  } else if (ArkEndsWith(here, "/include/ark")) {
    self_dir = StrPrint(NULL, "%s/../../bin", here);
  }
  U8 *hcc = "hcc";
  if (self_dir) {
    U8 *beside = StrPrint(NULL, "%s/hcc", self_dir);
    if (ArkExists(beside)) hcc = ArkQ(beside);
  }
  ark_hcc = ArkEnvOr("ARK_HCC", hcc);
  ark_cc = ArkEnvOr("ARK_CC", "cc");
  U8 *home = getenv("HOME");
  ark_home = ArkEnvOr("ARK_HOME", StrPrint(NULL, "%s/.ark", home ? home : "."));
  U8 *registry = NULL;
  if (self_dir) registry = StrPrint(NULL, "%s/../share/ark/covenants", self_dir);
  ark_registry = ArkEnvOr("ARK_REGISTRY", registry);
  ark_prelude = NULL;
  U8 *installed = self_dir ?
    StrPrint(NULL, "%s/../include/ark/Covenant.HH", self_dir) : NULL;
  U8 *beside_me = StrPrint(NULL, "%s/Covenant.HH", here);
  if (installed && ArkExists(installed)) ark_prelude = realpath(installed, NULL);
  else if (ArkExists(beside_me)) ark_prelude = beside_me;
  ark_darwin = System("test \"$(uname)\" = Darwin") == 0;
}

/* One ark command line; argv[0] is NULL when HolyC called */
I64 ArkCmd(I64 argc, U8 **argv)
{
  ArkSetup(argv[0]);
  if (argc < 2 || !StrCmp(argv[1], "-h") || !StrCmp(argv[1], "--help") ||
      !StrCmp(argv[1], "help")) {
    ArkUsage();
    return argc < 2;
  }
  U8 *cmd = argv[1];
  if (!StrCmp(cmd, "--version")) {
    "ark %s\n", ARK_VERSION;
    return 0;
  }
  if (!StrCmp(cmd, "list") && argc == 2) {
    ArkListPkgs(NULL);
    return 0;
  }
  if (argc < 3) {
    ArkUsage();
    return 2;
  }
  if (!StrCmp(cmd, "search")) {
    ArkListPkgs(argv[2]);
    return 0;
  }
  if (!StrCmp(cmd, "add")) {
    for (I64 i = 2; i < argc; i++) ArkAddPkg(".", argv[i]);
    return 0;
  }
  if (!StrCmp(cmd, "install")) {
    ArkInstallPkg(ArkCovenantLoad(argv[2]));
    return 0;
  }
  if (!StrCmp(cmd, "uninstall")) {
    ArkUninstallPkg(argv[2]);
    return 0;
  }

  if (!StrCmp(cmd, "new")) {
    ArkNewPkg(argv[2]);
    return 0;
  }
  if (!StrCmp(cmd, "info")) {
    ArkInfoPkg(ArkCovenantLoad(argv[2]));
    return 0;
  }
  if (!StrCmp(cmd, "fetch")) {
    for (I64 i = 2; i < argc; i++) ArkFetchPkg(ArkCovenantLoad(argv[i]));
    return 0;
  }
  if (!StrCmp(cmd, "build")) {
    Bool opt = FALSE;
    U8 *out = NULL, *pkg = NULL;
    for (I64 i = 2; i < argc; i++) {
      if (!StrCmp(argv[i], "-O")) opt = TRUE;
      else if (!StrCmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
      else if (!pkg) pkg = argv[i];
      else ArkDie("build: one package at a time");
    }
    if (!pkg) ArkDie("build: which package?");
    "built %s\n", ArkBuildPkg(ArkCovenantLoad(pkg), opt, out);
    return 0;
  }
  if (!StrCmp(cmd, "run")) {
    I64 first = argc;
    if (argc > 3) {
      if (StrCmp(argv[3], "--")) ArkDie("run: arguments go after --");
      first = 4;
    }
    return ArkRunPkg(ArkCovenantLoad(argv[2]), argc, argv, first);
  }
  if (!StrCmp(cmd, "judge") || !StrCmp(cmd, "baptize")) {
    Bool judge = !StrCmp(cmd, "judge");
    Bool also_judge = FALSE, into = FALSE;
    U8 *into_dir = NULL;
    for (I64 i = 2; i < argc; i++) {
      if (!StrCmp(argv[i], "--judge")) also_judge = TRUE;
      if (!StrCmp(argv[i], "--into")) into = TRUE;
      if (!strncmp(argv[i], "--into=", 7)) {
        into = TRUE;
        into_dir = argv[i] + 7;
      }
    }
    if (into) also_judge = TRUE;
    I64 pass = 0, fail = 0;
    for (I64 i = 2; i < argc; i++) {
      if (!strncmp(argv[i], "--", 2)) continue;
      ArkCovenant *cov = ArkCovenantLoad(argv[i]);
      U8 *dest = NULL;
      if (into) {
        dest = into_dir ? into_dir : StrPrint(NULL, "%s/holy/%s", ark_home, cov->name);
        if (into_dir && argc > 4) ArkDie("baptize --into=DIR: one package at a time");
      }
      Bool ok = judge ? ArkJudgePkg(cov) : ArkBaptizePkg(cov, also_judge, dest);
      if (ok) pass++; else fail++;
    }
    if (judge || also_judge)
      "%s: %d passed, %d failed\n", judge ? "judge" : "baptize", pass, fail;
    return fail != 0;
  }
  ArkUsage();
  return 2;
}

/* ---- from HolyC ------------------------------------------------------- */

/* Run an ark command; an error (ArkDie) is caught here as exit status 2
 * instead of ending the program, so the REPL goes on */
I64 ArkGuard(I64 argc, U8 **argv)
{
  if (ark_catching) return ArkCmd(argc, argv);
  ark_catching = TRUE;
  I64 rc = 2;
  try {
    rc = ArkCmd(argc, argv);
  } catch {
    rc = 2;
    ark_quiet = FALSE;
  }
  ark_catching = FALSE;
  return rc;
}

I64 ArkDo(U8 *cmd, U8 *a=NULL, U8 *b=NULL, U8 *c=NULL)
{
  U8 **argv = CAlloc(6 * sizeof(U8 *));
  I64 argc = 1;   /* argv[0] NULL: called from HolyC */
  argv[argc++] = cmd;
  if (a) argv[argc++] = a;
  if (b) argv[argc++] = b;
  if (c) argv[argc++] = c;
  return ArkGuard(argc, argv);
}

/* Ark("build cjson -O"); is `ark build cjson -O` */
I64 Ark(U8 *line)
{
  PtrVec *w = ArkWords(line);
  U8 **argv = CAlloc((w->size + 2) * sizeof(U8 *));
  for (I64 i = 0; i < w->size; i++) argv[i + 1] = w->entries[i];
  return ArkGuard(w->size + 1, argv);
}

I64 ArkNew(U8 *name)                  { return ArkDo("new", name); }
I64 ArkInfo(U8 *pkg)                  { return ArkDo("info", pkg); }
I64 ArkFetch(U8 *pkg)                 { return ArkDo("fetch", pkg); }
I64 ArkBuild(U8 *pkg, Bool opt=FALSE) { return ArkDo("build", pkg, opt ? "-O" : NULL); }
I64 ArkRun(U8 *pkg)                   { return ArkDo("run", pkg); }
I64 ArkJudge(U8 *pkg)                 { return ArkDo("judge", pkg); }
I64 ArkList()                         { return ArkDo("list"); }
I64 ArkSearch(U8 *word)               { return ArkDo("search", word); }
I64 ArkAdd(U8 *pkg)                   { return ArkDo("add", pkg); }
I64 ArkInstall(U8 *pkg)               { return ArkDo("install", pkg); }
I64 ArkUninstall(U8 *name)            { return ArkDo("uninstall", name); }
I64 ArkBaptize(U8 *pkg, Bool judge=FALSE)
{
  return ArkDo("baptize", pkg, judge ? "--judge" : NULL);
}
/* Its C as a HolyC package of its own: ArkConvert("cjson"); then
 * Uses("cjson.holy"); */
I64 ArkConvert(U8 *pkg)               { return ArkDo("baptize", pkg, "--into"); }
