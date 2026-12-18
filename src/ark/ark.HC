/* Ark: the package and build tool of hcc, written in HolyC.
 *
 * Terry Davis's TempleOS kept everything in one place, compiled from
 * source on demand. The Ark of the Covenant carried the tablets; this
 * Ark carries Covenants, one per package: a short text file that says
 * where the sources live, at which commit, and which files to build.
 * A package's own build scripts are never run, only hcc (and cc, to
 * judge hcc against it, and to link the shared library -jit loads).
 *
 *   ark new <name>              a HolyC project: Covenant + Main.HC
 *   ark info <pkg>              what a Covenant says, and where it lives
 *   ark fetch <pkg>             clone its source at the pinned commit
 *   ark build <pkg> [-O] [-o f] compile it with hcc
 *   ark run <pkg> [-- args]     run it under hcc -jit
 *   ark judge <pkg>             cc vs hcc (-jit, AOT, -O): same output
 *                               and exit status, or it fails
 *   ark baptize <pkg> [--judge] convert its C to HolyC, a file each;
 *                               with --judge, that HolyC must also
 *                               agree with cc (AOT, -O, -jit)
 *
 * <pkg> is a Covenant file, a directory holding one, or a name looked
 * up in the registry ($ARK_REGISTRY, else <ark's dir>/../share/ark/covenants).
 *
 * Environment:
 *   ARK_HOME      sources and builds (default $HOME/.ark)
 *   ARK_HCC       the hcc command (default: hcc next to ark, else hcc)
 *   ARK_CC        the reference C compiler for judge (default cc)
 *   ARK_REGISTRY  where named Covenants live
 *
 * A Covenant:
 *
 *   # comment
 *   name    = cjson
 *   version = 1.7.18
 *   about   = JSON parser in ANSI C
 *   source  = https://github.com/DaveGamble/cJSON.git
 *   pin     = 6d9f2443ab071f86e5d9b43025a40929ec41c46c
 *   c       = cJSON.c          (C sources, relative to the source root)
 *   holyc   =                  (HolyC sources)
 *   test    = test.c           (the program judge and run build)
 *   include = .                (-I directories; default the source root)
 *   defines = HAVE_UNISTD_H    (-D names, for both compilers)
 *   uses    = cjson            (packages it builds on)
 *   clibs   = -lm              (linker arguments)
 *   mask    = [0-9]+ms$        (sed -E regex blanked in judged output)
 *   timeout = 20               (seconds per judged run) */

extern "c" U8 *getenv(U8 *name);
extern "c" U8 *realpath(U8 *path, U8 *resolved);
extern "c" I32 access(U8 *path, I32 mode);
extern "c" I32 fflush(U0 *stream);
extern "c" U8 *strstr(U8 *haystack, U8 *needle);

#define ARK_VERSION "0.1.0"

class Covenant
{
  U8 *file;      /* absolute path of the Covenant */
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

/* ---- small helpers ---------------------------------------------------- */

U0 Die(U8 *fmt, ...)
{
  U8 *msg = StrPrintJoin(NULL, fmt, argc, argv);
  Write(2, "ark: ", 5);
  Write(2, msg, StrLen(msg));
  Write(2, "\n", 1);
  Exit(2);
}

U8 *Dup(U8 *s)
{
  I64 len = StrLen(s);
  U8 *d = MAlloc(len + 1);
  MemCpy(d, s, len);
  d[len] = '\0';
  return d;
}

U8 *DupN(U8 *s, I64 len)
{
  U8 *d = MAlloc(len + 1);
  if (len > 0) MemCpy(d, s, len);
  d[len] = '\0';
  return d;
}

/* system(3), with what ark printed so far written out first, so its
 * output and the command's stay in order */
I64 Sys(U8 *cmd)
{
  fflush(NULL);
  return System(cmd);
}

Bool IsBlank(U8 ch)
{
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

/* A copy of s without leading and trailing blanks */
U8 *Trim(U8 *s, I64 len)
{
  I64 i = 0;
  while (i < len && IsBlank(s[i])) i++;
  while (len > i && IsBlank(s[len - 1])) len--;
  return DupN(s + i, len - i);
}

Bool Exists(U8 *path)
{
  return access(path, 0) == 0;
}

/* `s` in single quotes for /bin/sh */
U8 *Q(U8 *s)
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
PtrVec *Words(U8 *s)
{
  PtrVec *v = PtrVecNew();
  if (!s) return v;
  I64 i = 0;
  while (s[i]) {
    while (s[i] && IsBlank(s[i])) i++;
    I64 start = i;
    while (s[i] && !IsBlank(s[i])) i++;
    if (i > start) PtrVecPush(v, DupN(s + start, i - start));
  }
  return v;
}

Bool EndsWith(U8 *s, U8 *suffix)
{
  I64 a = StrLen(s), b = StrLen(suffix);
  return a >= b && !StrCmp(s + a - b, suffix);
}

/* Run a shell command, echoing it unless quiet. Returns its exit status
 * as the shell reports it (128+n for a signal). */
I64 Run(U8 *cmd)
{
  if (!ark_quiet) "  $ %s\n", cmd;
  I64 st = Sys(cmd);
  if (st & 0x7f) return 128 + (st & 0x7f);
  return (st >> 8) & 0xff;
}

U0 MkDirP(U8 *path)
{
  U8 *cmd = StrPrint(NULL, "mkdir -p %s", Q(path));
  if (Sys(cmd) != 0) Die("cannot create %s", path);
}

U8 *ReadAll(U8 *path)
{
  I64 size = 0;
  U8 *buf = FileRead(path, &size);
  if (!buf) return NULL;
  buf[size] = '\0';
  return buf;
}

U0 WriteAll(U8 *path, U8 *text)
{
  if (!FileWrite(path, text, StrLen(text), O_CREAT | O_RDWR | O_TRUNC))
    Die("cannot write %s", path);
}

/* ---- Covenants -------------------------------------------------------- */

U0 CovenantSet(Covenant *cov, U8 *key, U8 *val, I64 lineno)
{
  if      (!StrCmp(key, "name"))    cov->name = val;
  else if (!StrCmp(key, "version")) cov->version = val;
  else if (!StrCmp(key, "about"))   cov->about = val;
  else if (!StrCmp(key, "source"))  cov->source = val;
  else if (!StrCmp(key, "pin"))     cov->pin = val;
  else if (!StrCmp(key, "c"))       cov->c = val;
  else if (!StrCmp(key, "holyc"))   cov->holyc = val;
  else if (!StrCmp(key, "test"))    cov->test = val;
  else if (!StrCmp(key, "uses"))    cov->uses = val;
  else if (!StrCmp(key, "defines")) {
    if (StrFirstOcc(val, "="))
      Die("%s:%d: defines are names: hcc's -D takes no value", cov->file, lineno);
    cov->defines = val;
  }
  else if (!StrCmp(key, "include")) cov->include = val;
  else if (!StrCmp(key, "clibs"))   cov->clibs = val;
  else if (!StrCmp(key, "mask"))    cov->mask = val;
  else if (!StrCmp(key, "timeout")) cov->timeout = Atoi(val);
  else Die("%s:%d: unknown key '%s'", cov->file, lineno, key);
}

/* Where a <pkg> argument names a Covenant */
U8 *CovenantFind(U8 *arg)
{
  U8 *path = NULL;
  if (EndsWith(arg, "Covenant") && Exists(arg)) {
    path = arg;
  } else {
    U8 *in_dir = StrPrint(NULL, "%s/Covenant", arg);
    if (Exists(in_dir)) {
      path = in_dir;
    } else if (ark_registry) {
      U8 *in_reg = StrPrint(NULL, "%s/%s/Covenant", ark_registry, arg);
      if (Exists(in_reg)) path = in_reg;
    }
  }
  if (!path) Die("no Covenant for '%s' (a file, a directory holding one, "
                 "or a name in %s)", arg, ark_registry ? ark_registry : "the registry");
  U8 *abs = realpath(path, NULL);
  if (!abs) Die("cannot resolve %s", path);
  return abs;
}

Covenant *CovenantLoad(U8 *arg)
{
  Covenant *cov = CAlloc(sizeof(Covenant));
  cov->file = CovenantFind(arg);
  cov->dir = Dup(cov->file);
  U8 *slash = StrLastOcc(cov->dir, "/");
  if (slash) *slash = '\0';
  cov->timeout = 20;

  U8 *text = ReadAll(cov->file);
  if (!text) Die("cannot read %s", cov->file);
  I64 lineno = 0;
  U8 *line = text, *last_key = NULL, *last_val = NULL;
  while (*line) {
    lineno++;
    U8 *end = line;
    while (*end && *end != '\n') end++;
    U8 *l = Trim(line, end - line);
    if (l[0] && l[0] != '#') {
      if (IsBlank(line[0]) && last_key) {
        /* an indented line goes on with the value above it */
        last_val = StrPrint(NULL, "%s %s", last_val, l);
        CovenantSet(cov, last_key, last_val, lineno);
      } else {
        U8 *eq = StrFirstOcc(l, "=");
        if (!eq) Die("%s:%d: expected 'key = value'", cov->file, lineno);
        last_key = Trim(l, eq - l);
        last_val = Trim(eq + 1, StrLen(eq + 1));
        CovenantSet(cov, last_key, last_val, lineno);
      }
    }
    line = *end ? end + 1 : end;
  }

  if (!cov->name || !cov->name[0]) Die("%s: no name", cov->file);
  for (I64 i = 0; cov->name[i]; i++) {
    U8 ch = cov->name[i];
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.'))
      Die("%s: name '%s' may only hold letters, digits, - _ .",
          cov->file, cov->name);
  }
  if (cov->source && !cov->pin)
    Die("%s: a source needs a pin (a commit), so every build is the same",
        cov->file);
  if (!cov->c && !cov->holyc && !cov->test && !cov->uses)
    Die("%s: nothing to build (no c, holyc or test)", cov->file);
  if (cov->timeout <= 0) cov->timeout = 20;

  if (cov->source) {
    cov->root = StrPrint(NULL, "%s/src/%s", ark_home, cov->name);
    cov->build = StrPrint(NULL, "%s/build/%s", ark_home, cov->name);
  } else {
    cov->root = cov->dir;
    cov->build = StrPrint(NULL, "%s/build", cov->dir);
  }
  return cov;
}

Covenant *CovenantLoad(U8 *arg);

Bool Named(PtrVec *covs, U8 *name)
{
  for (I64 i = 0; i < covs->size; i++)
    if (!StrCmp((covs->entries[i])(Covenant *)->name, name)) return TRUE;
  return FALSE;
}

U0 DepsInto(Covenant *cov, PtrVec *out, PtrVec *chain)
{
  PtrVec *names = Words(cov->uses);
  for (I64 i = 0; i < names->size; i++) {
    U8 *n = names->entries[i];
    /* a path is relative to the Covenant using it; else a registry name */
    U8 *arg = n;
    if (StrFirstOcc(n, "/") && n[0] != '/')
      arg = StrPrint(NULL, "%s/%s", cov->dir, n);
    Covenant *d = CovenantLoad(arg);
    if (!StrCmp(d->name, cov->name) || Named(chain, d->name))
      Die("%s: uses %s, which uses it back", cov->name, d->name);
    if (Named(out, d->name)) continue;
    PtrVecPush(chain, d);
    DepsInto(d, out, chain);
    Bool ok;
    PtrVecPop(chain, &ok);
    PtrVecPush(out, d);
  }
}

PtrVec *Deps(Covenant *cov)
{
  if (!cov->deps) {
    cov->deps = PtrVecNew();
    PtrVec *chain = PtrVecNew();
    PtrVecPush(chain, cov);
    DepsInto(cov, cov->deps, chain);
  }
  return cov->deps;
}

U0 PushPaths(PtrVec *out, Covenant *cov, U8 *list)
{
  PtrVec *w = Words(list);
  for (I64 i = 0; i < w->size; i++) {
    U8 *f = w->entries[i];
    PtrVecPush(out, f[0] == '/' ? f : StrPrint(NULL, "%s/%s", cov->root, f));
  }
}

/* Every source, as a full path: what it uses (c, holyc), then its own
 * c, holyc and, with_test, its test program */
PtrVec *Sources(Covenant *cov, Bool with_test)
{
  PtrVec *all = PtrVecNew();
  PtrVec *deps = Deps(cov);
  for (I64 i = 0; i < deps->size; i++) {
    Covenant *d = deps->entries[i];
    PushPaths(all, d, d->c);
    PushPaths(all, d, d->holyc);
  }
  PushPaths(all, cov, cov->c);
  PushPaths(all, cov, cov->holyc);
  if (with_test) PushPaths(all, cov, cov->test);
  return all;
}

Bool CovenantAllC(Covenant *cov)
{
  PtrVec *srcs = Sources(cov, TRUE);
  for (I64 i = 0; i < srcs->size; i++)
    if (!EndsWith(srcs->entries[i], ".c")) return FALSE;
  return TRUE;
}

/* -I flags of one package */
U8 *OwnIncludes(Covenant *cov)
{
  PtrVec *dirs = Words(cov->include);
  if (dirs->size == 0) return StrPrint(NULL, " -I%s", Q(cov->root));
  U8 *flags = Dup("");
  for (I64 i = 0; i < dirs->size; i++) {
    U8 *d = dirs->entries[i];
    U8 *full = d[0] == '/' ? d : StrPrint(NULL, "%s/%s", cov->root, d);
    flags = StrPrint(NULL, "%s -I%s", flags, Q(full));
  }
  return flags;
}

/* -I flags for both compilers: its own, then those of what it uses */
U8 *CovenantIncludes(Covenant *cov)
{
  U8 *flags = OwnIncludes(cov);
  PtrVec *deps = Deps(cov);
  for (I64 i = 0; i < deps->size; i++)
    flags = StrPrint(NULL, "%s%s", flags, OwnIncludes(deps->entries[i]));
  return flags + 1; /* no leading space */
}

/* ---- fetch ------------------------------------------------------------ */

U0 FetchOne(Covenant *cov)
{
  if (!cov->source) return; /* a local project: its sources are here */
  U8 *git = StrPrint(NULL, "%s/.git", cov->root);
  U8 *qroot = Q(cov->root);
  if (!Exists(git)) {
    MkDirP(StrPrint(NULL, "%s/src", ark_home));
    if (Run(StrPrint(NULL, "git clone -q %s %s", Q(cov->source), qroot)))
      Die("%s: cannot fetch %s", cov->name, cov->source);
  }
  /* Offline once the pinned commit is here */
  U8 *have = StrPrint(NULL, "git -C %s cat-file -e %s^{commit} 2>/dev/null",
                      qroot, Q(cov->pin));
  if (Sys(have) != 0) {
    if (Run(StrPrint(NULL, "git -C %s fetch -q origin", qroot)))
      Die("%s: cannot fetch %s", cov->name, cov->source);
  }
  U8 *at = StrPrint(NULL, "test \"$(git -C %s rev-parse HEAD)\" = "
                    "\"$(git -C %s rev-parse %s^{commit})\"",
                    qroot, qroot, Q(cov->pin));
  if (Sys(at) != 0) {
    if (Run(StrPrint(NULL, "git -C %s checkout -q %s", qroot, Q(cov->pin))))
      Die("%s: cannot check out %s", cov->name, cov->pin);
  }
}

U0 Fetch(Covenant *cov)
{
  PtrVec *deps = Deps(cov);
  for (I64 i = 0; i < deps->size; i++) FetchOne(deps->entries[i]);
  FetchOne(cov);
}

/* ---- build ------------------------------------------------------------ */

/* hcc compiles one file per run, so a package builds the way C does:
 * every C source its own object (`hcc -c`), linked into the program
 * that hcc compiles last, the main file. HolyC sources are one unit, as
 * in TempleOS: a root that #includes them all is the main file. -jit has
 * no linker: it loads the objects as one shared library. */
class Plan
{
  PtrVec *units;  /* compiled to objects, full paths */
  PtrVec *incs;   /* each unit's own -I flags ("" for none) */
  U8 *main;
  U8 *main_inc;
};

Bool ark_darwin = FALSE;

PtrVec *Filter(PtrVec *files, U8 *suffix, Bool keep)
{
  PtrVec *out = PtrVecNew();
  for (I64 i = 0; i < files->size; i++)
    if (EndsWith(files->entries[i], suffix) == keep)
      PtrVecPush(out, files->entries[i]);
  return out;
}

U8 *Basename(U8 *path)
{
  U8 *slash = StrLastOcc(path, "/");
  return slash ? slash + 1 : path;
}

U8 *Dirname(U8 *path)
{
  U8 *dir = Dup(path);
  U8 *slash = StrLastOcc(dir, "/");
  if (slash) *slash = '\0';
  return dir;
}

/* The HolyC files as one unit */
U8 *WriteHolyRoot(Covenant *cov, PtrVec *holy)
{
  MkDirP(cov->build);
  U8 *root = StrPrint(NULL, "%s/%s.ark.HC", cov->build, cov->name);
  U8 *text = StrPrint(NULL, "/* Written by ark from %s */\n", cov->file);
  for (I64 i = 0; i < holy->size; i++)
    text = StrPrint(NULL, "%s#include \"%s\"\n", text, holy->entries[i]);
  WriteAll(root, text);
  return root;
}

U0 CheckSources(Covenant *cov, PtrVec *srcs)
{
  if (srcs->size == 0) Die("%s: no sources to build", cov->name);
  for (I64 i = 0; i < srcs->size; i++) {
    U8 *f = srcs->entries[i];
    if (!Exists(f)) Die("%s: no source %s", cov->name, f);
    if (!EndsWith(f, ".c") && !EndsWith(f, ".HC"))
      Die("%s: %s is neither .c nor .HC", cov->name, f);
  }
}

/* -D flags. hcc's -D takes no value. */
U8 *Defines(Covenant *cov)
{
  PtrVec *w = Words(cov->defines);
  U8 *flags = Dup("");
  for (I64 i = 0; i < w->size; i++)
    flags = StrPrint(NULL, "%s -D%s", flags, Q(w->entries[i]));
  return flags;
}

/* Every -I of the package and what it uses; -D are per package */
U8 *HccFlags(Covenant *cov)
{
  return CovenantIncludes(cov);
}

U0 PlanAdd(Plan *plan, Covenant *owner, PtrVec *files)
{
  for (I64 i = 0; i < files->size; i++) {
    PtrVecPush(plan->units, files->entries[i]);
    PtrVecPush(plan->incs, Defines(owner));
  }
}

/* Each C file compiled with the defines of the package it belongs to */
Plan *PlanBuild(Covenant *cov)
{
  CheckSources(cov, Sources(cov, TRUE));
  Plan *plan = CAlloc(sizeof(Plan));
  plan->units = PtrVecNew();
  plan->incs = PtrVecNew();
  PtrVec *holy = PtrVecNew();
  PtrVec *deps = Deps(cov);
  for (I64 i = 0; i < deps->size; i++) {
    Covenant *d = deps->entries[i];
    PtrVec *files = PtrVecNew();
    PushPaths(files, d, d->c);
    PushPaths(files, d, d->holyc);
    PlanAdd(plan, d, Filter(files, ".c", TRUE));
    PtrVec *h = Filter(files, ".c", FALSE);
    for (I64 j = 0; j < h->size; j++) PtrVecPush(holy, h->entries[j]);
  }
  PtrVec *own = PtrVecNew();
  PushPaths(own, cov, cov->c);
  PushPaths(own, cov, cov->holyc);
  PushPaths(own, cov, cov->test);
  PlanAdd(plan, cov, Filter(own, ".c", TRUE));
  PtrVec *h = Filter(own, ".c", FALSE);
  for (I64 j = 0; j < h->size; j++) PtrVecPush(holy, h->entries[j]);

  plan->main_inc = Defines(cov);
  if (holy->size) {
    plan->main = WriteHolyRoot(cov, holy);
  } else {
    /* The last C file, the test program if there is one, is the main */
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
U8 *Objects(Covenant *cov, Plan *plan, Bool opt, U8 *dir, U8 *err)
{
  Sys(StrPrint(NULL, "rm -rf %s", Q(dir)));
  MkDirP(dir);
  U8 *objs = Dup("");
  for (I64 i = 0; i < plan->units->size; i++) {
    U8 *src = plan->units->entries[i];
    U8 *obj = StrPrint(NULL, "%s/%02d-%s.o", dir, i, Basename(src));
    U8 *cmd = StrPrint(NULL, "%s %s-c -fPIC %s%s %s -o %s%s%s", ark_hcc,
                       opt ? "-O " : "", HccFlags(cov), plan->incs->entries[i],
                       Q(src), Q(obj), err ? " 2>" : "", err ? Q(err) : "");
    if (Run(cmd)) return NULL;
    objs = StrPrint(NULL, "%s%s%s", objs, i ? " " : "", obj);
  }
  return objs;
}

/* -clibs: the objects (or shared library) and the Covenant's own */
U8 *ClibsFlag(Covenant *cov, U8 *objs)
{
  U8 *libs = StrPrint(NULL, "%s%s%s", objs ? objs : "",
                      objs && objs[0] && cov->clibs ? " " : "",
                      cov->clibs ? cov->clibs : "");
  if (!libs[0]) return "";
  return StrPrint(NULL, " -clibs=%s", Q(libs));
}

/* The program, linked; FALSE when it does not compile */
Bool Link(Covenant *cov, Plan *plan, Bool opt, U8 *objs, U8 *out, U8 *err)
{
  U8 *cmd = StrPrint(NULL, "%s %s%s%s %s%s -o %s%s%s", ark_hcc,
                     opt ? "-O " : "", HccFlags(cov), plan->main_inc,
                     Q(plan->main), ClibsFlag(cov, objs), Q(out),
                     err ? " 2>" : "", err ? Q(err) : "");
  return Run(cmd) == 0;
}

/* The objects as one shared library, for -jit; "" when there are none */
U8 *SharedLib(Covenant *cov, U8 *objs, U8 *dir, U8 *err)
{
  if (!objs[0]) return "";
  U8 *lib = StrPrint(NULL, "%s/lib%s.%s", dir, cov->name,
                     ark_darwin ? "dylib" : "so");
  U8 *cmd = StrPrint(NULL, "%s -shared %s%s -o %s%s%s", ark_cc,
                     ark_darwin ? "-undefined dynamic_lookup " : "", objs,
                     Q(lib), err ? " 2>" : "", err ? Q(err) : "");
  if (Run(cmd)) return NULL;
  return lib;
}

U8 *JitCmd(Covenant *cov, Plan *plan, U8 *lib)
{
  return StrPrint(NULL, "%s -jit %s%s %s%s", ark_hcc, HccFlags(cov),
                  plan->main_inc, Q(plan->main), ClibsFlag(cov, lib));
}

U8 *Build(Covenant *cov, Bool opt, U8 *out)
{
  Fetch(cov);
  Plan *plan = PlanBuild(cov);
  if (!out) out = StrPrint(NULL, "%s/%s", cov->build, cov->name);
  U8 *objs = Objects(cov, plan, opt,
                     StrPrint(NULL, "%s/obj%s", cov->build, opt ? "-O" : ""), NULL);
  if (!objs || !Link(cov, plan, opt, objs, out, NULL))
    Die("%s: hcc failed", cov->name);
  return out;
}

/* ---- judge ------------------------------------------------------------ */

/* Run `cmd` in `dir` under the covenant's alarm. stdout, masked, goes to
 * out; stderr to err. Returns the exit status (142 for a timeout). */
I64 Observe(Covenant *cov, U8 *dir, U8 *cmd, U8 *out, U8 *err)
{
  U8 *rc_file = StrPrint(NULL, "%s.rc", out);
  U8 *raw = StrPrint(NULL, "%s.raw", out);
  U8 *sh = StrPrint(NULL,
    "cd %s && { perl -e 'alarm shift; exec @ARGV' %d %s >%s 2>%s; } 2>/dev/null; "
    "echo $? >%s",
    Q(dir), cov->timeout, cmd, Q(raw), Q(err), Q(rc_file));
  Sys(sh);
  if (cov->mask && cov->mask[0]) {
    U8 *re = StrPrint(NULL, "s/%s/N/", cov->mask);
    Sys(StrPrint(NULL, "sed -E %s %s >%s", Q(re), Q(raw), Q(out)));
  } else {
    Sys(StrPrint(NULL, "cp %s %s", Q(raw), Q(out)));
  }
  U8 *rc = ReadAll(rc_file);
  if (!rc) return -1;
  return Atoi(rc);
}

Bool SameFile(U8 *a, U8 *b)
{
  return Sys(StrPrint(NULL, "cmp -s %s %s", Q(a), Q(b))) == 0;
}

I64 Lines(U8 *path)
{
  U8 *text = ReadAll(path);
  if (!text) return 0;
  I64 n = 0;
  for (I64 i = 0; text[i]; i++) if (text[i] == '\n') n++;
  return n;
}

U0 ShowErrors(U8 *err)
{
  Sys(StrPrint(NULL,
    "sed 's/\\x1b\\[[0-9;]*m//g' %s | grep -m3 -A3 -E 'rror|ERROR' | head -8",
    Q(err)));
}

/* What cc's build of every C source does: writes <work>/want, returns
 * the exit status, or -1 when cc rejects it */
I64 Reference(Covenant *cov, U8 *work, U8 *want, U8 *extra)
{
  U8 *ref = StrPrint(NULL, "%s/ref", work);
  U8 *err = StrPrint(NULL, "%s/ref.err", work);
  U8 *libs = cov->clibs && cov->clibs[0] ? cov->clibs : "-lm";
  Plan *plan = PlanBuild(cov);
  U8 *dir = StrPrint(NULL, "%s/obj-ref", work);
  MkDirP(dir);
  U8 *objs = Dup("");
  Bool ok = TRUE;
  for (I64 i = 0; ok && i <= plan->units->size; i++) {
    Bool last = i == plan->units->size;
    U8 *src = last ? plan->main : plan->units->entries[i];
    U8 *flags = last ? plan->main_inc : plan->incs->entries[i];
    U8 *obj = StrPrint(NULL, "%s/%02d-%s.o", dir, i, Basename(src));
    U8 *cmd = StrPrint(NULL, "%s -w -c %s%s%s %s -o %s 2>%s", ark_cc, extra,
                       CovenantIncludes(cov), flags, Q(src), Q(obj), Q(err));
    ok = Sys(cmd) == 0;
    objs = StrPrint(NULL, "%s %s", objs, Q(obj));
  }
  if (ok)
    ok = Sys(StrPrint(NULL, "%s%s -o %s %s 2>%s", ark_cc, objs, Q(ref),
                      libs, Q(err))) == 0;
  if (!ok) {
    "FAIL %s: the C compiler rejects it\n", cov->name;
    Sys(StrPrint(NULL, "head -3 %s", Q(err)));
    return -1;
  }
  return Observe(cov, work, "./ref", want, StrPrint(NULL, "%s/ref.run.err", work));
}

/* Build `plan` with hcc and run it three ways; each must match want and
 * wrc. AOT first: a compile error and a crash are then told apart. */
Bool Agree(Covenant *cov, U8 *work, Plan *plan, U8 *want, I64 wrc, U8 *what)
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
    U8 *objs = Objects(cov, plan, opt,
                       StrPrint(NULL, "%s/obj-%s", work, mode), err);
    U8 *lib = NULL;
    Bool built = objs != NULL;
    if (built && !StrCmp(mode, "jit")) {
      lib = SharedLib(cov, objs, StrPrint(NULL, "%s/obj-%s", work, mode), err);
      built = lib != NULL;
    } else if (built) {
      built = Link(cov, plan, opt, objs, bin, err);
    }
    if (!built) {
      "FAIL %s%s [%s]: hcc cannot compile it\n", cov->name, what, mode;
      ShowErrors(err);
      ok = FALSE;
      continue;
    }
    if (lib) rc = Observe(cov, work, JitCmd(cov, plan, lib), got, err);
    else rc = Observe(cov, work, "./bin", got, StrPrint(NULL, "%s/run.err", work));
    if (rc != wrc || !SameFile(want, got)) {
      "FAIL %s%s [%s] exit %d, want %d\n", cov->name, what, mode, rc, wrc;
      ShowErrors(err);
      Sys(StrPrint(NULL, "diff %s %s | head -6", Q(want), Q(got)));
      ok = FALSE;
    }
  }
  return ok;
}

U8 *WorkDir(Covenant *cov, U8 *kind)
{
  U8 *work = StrPrint(NULL, "%s/%s", cov->build, kind);
  Sys(StrPrint(NULL, "rm -rf %s", Q(work)));
  MkDirP(work);
  return work;
}

Bool Judge(Covenant *cov)
{
  if (!CovenantAllC(cov)) Die("%s: judge needs C sources only", cov->name);
  if (!cov->test) Die("%s: judge needs a test program", cov->name);
  Fetch(cov);
  Bool quiet = ark_quiet;
  ark_quiet = TRUE;
  U8 *work = WorkDir(cov, "judge");
  U8 *want = StrPrint(NULL, "%s/want", work);
  I64 wrc = Reference(cov, work, want, "");
  Bool ok = wrc >= 0 && Agree(cov, work, PlanBuild(cov), want, wrc, "");
  ark_quiet = quiet;
  if (ok) "ok   %s (%d lines of output agree)\n", cov->name, Lines(want);
  return ok;
}

/* ---- baptize ---------------------------------------------------------- */

/* Every C source becomes its own HolyC file in <build>/holy, built the
 * same way: each an object, the last (the test program) the main file.
 * A HolyC file keeps its C file's #include "..." lines, so it is
 * compiled with -I of that file's directory. */
Bool Baptize(Covenant *cov, Bool judge)
{
  if (!CovenantAllC(cov)) Die("%s: baptize needs C sources", cov->name);
  Fetch(cov);
  Bool quiet = ark_quiet;
  ark_quiet = judge;
  Plan *cplan = PlanBuild(cov);
  PtrVec *srcs = PtrVecNew(), *defs = PtrVecNew();
  for (I64 i = 0; i < cplan->units->size; i++) {
    PtrVecPush(srcs, cplan->units->entries[i]);
    PtrVecPush(defs, cplan->incs->entries[i]);
  }
  PtrVecPush(srcs, cplan->main);
  PtrVecPush(defs, cplan->main_inc);
  U8 *holy_dir = StrPrint(NULL, "%s/holy", cov->build);
  Sys(StrPrint(NULL, "rm -rf %s", Q(holy_dir)));
  MkDirP(holy_dir);
  U8 *err = StrPrint(NULL, "%s/baptize.err", cov->build);
  Plan *plan = CAlloc(sizeof(Plan));
  plan->units = PtrVecNew();
  plan->incs = PtrVecNew();
  for (I64 i = 0; i < srcs->size; i++) {
    U8 *src = srcs->entries[i];
    U8 *base = Basename(src);
    U8 *holy = StrPrint(NULL, "%s/%02d-%s", holy_dir, i,
                        DupN(base, StrLen(base) - 2));
    holy = StrPrint(NULL, "%s.HC", holy);
    U8 *inc = StrPrint(NULL, " -I%s%s", Q(Dirname(src)), defs->entries[i]);
    U8 *cmd = StrPrint(NULL, "%s -baptize %s%s %s -o %s 2>%s", ark_hcc,
                       HccFlags(cov), inc, Q(src), Q(holy), Q(err));
    if (Run(cmd)) {
      "FAIL %s: baptize %s: ", cov->name, base;
      Sys(StrPrint(NULL, "head -c 300 %s", Q(err)));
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

  U8 *work = WorkDir(cov, "baptize");
  U8 *want = StrPrint(NULL, "%s/want", work);
  I64 wrc = Reference(cov, work, want,
                      "-Wno-parentheses -include stdio.h -include stdlib.h "
                      "-include string.h ");
  Bool ok = wrc >= 0 && Agree(cov, work, plan, want, wrc, " (baptized)");
  ark_quiet = quiet;
  if (ok) "ok   %s baptized (%d lines of output agree)\n", cov->name, Lines(want);
  return ok;
}

/* ---- new, info, run --------------------------------------------------- */

U0 New(U8 *name)
{
  if (Exists(name)) Die("%s already exists", name);
  MkDirP(name);
  WriteAll(StrPrint(NULL, "%s/Covenant", name), StrPrint(NULL,
    "# Built by `ark build %s`, run by `ark run %s`\n"
    "name    = %s\n"
    "version = 0.1.0\n"
    "holyc   = Main.HC\n", name, name, name));
  WriteAll(StrPrint(NULL, "%s/Main.HC", name), StrPrint(NULL,
    "/* %s */\n"
    "\n"
    "I32 Main(I32 argc, U8 **argv)\n"
    "{\n"
    "  \"In the beginning was the Word, and the Word was %s.\\n\";\n"
    "  return 0;\n"
    "}\n", name, name));
  "created %s/Covenant and %s/Main.HC\n", name, name;
}

U0 Info(Covenant *cov)
{
  "name     %s\n", cov->name;
  if (cov->version) "version  %s\n", cov->version;
  if (cov->about)   "about    %s\n", cov->about;
  "covenant %s\n", cov->file;
  if (cov->source)  "source   %s @ %s\n", cov->source, cov->pin;
  "root     %s%s\n", cov->root, Exists(cov->root) ? "" : " (not fetched)";
  if (cov->c)       "c        %s\n", cov->c;
  if (cov->holyc)   "holyc    %s\n", cov->holyc;
  if (cov->test)    "test     %s\n", cov->test;
  if (cov->uses)    "uses     %s\n", cov->uses;
  if (cov->defines) "defines  %s\n", cov->defines;
  "build    %s\n", cov->build;
}

I64 RunPkg(Covenant *cov, I64 argc, U8 **argv, I64 first)
{
  Fetch(cov);
  Plan *plan = PlanBuild(cov);
  U8 *dir = StrPrint(NULL, "%s/obj-jit", cov->build);
  U8 *objs = Objects(cov, plan, FALSE, dir, NULL);
  U8 *lib = objs ? SharedLib(cov, objs, dir, NULL) : NULL;
  if (!lib) Die("%s: hcc failed", cov->name);
  U8 *cmd = JitCmd(cov, plan, lib);
  for (I64 i = first; i < argc; i++)
    cmd = StrPrint(NULL, "%s %s", cmd, Q(argv[i]));
  Bool quiet = ark_quiet;
  ark_quiet = TRUE;
  I64 rc = Run(cmd);
  ark_quiet = quiet;
  return rc;
}

/* ---- main ------------------------------------------------------------- */

U0 Usage()
{
  "ark %s - the package tool of hcc\n"
  "\n"
  "  ark new <name>              start a HolyC project\n"
  "  ark info <pkg>              show a Covenant\n"
  "  ark fetch <pkg>             fetch its source at the pinned commit\n"
  "  ark build <pkg> [-O] [-o f] compile it with hcc\n"
  "  ark run <pkg> [-- args]     run it under hcc -jit\n"
  "  ark judge <pkg>...          cc vs hcc (-jit, AOT, -O) must agree\n"
  "  ark baptize <pkg>... [--judge]\n"
  "                              convert its C to HolyC, a file each\n"
  "                              (and judge that as above)\n"
  "\n"
  "<pkg>: a Covenant, a directory holding one, or a registry name.\n",
  ARK_VERSION;
}

U8 *EnvOr(U8 *name, U8 *fallback)
{
  U8 *v = getenv(name);
  if (v && v[0]) return v;
  return fallback;
}

/* Run as a bare `ark`, the shell found it on $PATH: find it the same way */
U8 *OnPath(U8 *name)
{
  U8 *path = getenv("PATH");
  if (!path) return NULL;
  U8 *p = path;
  while (TRUE) {
    U8 *end = StrFirstOcc(p, ":");
    I64 len = end ? end - p : StrLen(p);
    U8 *dir = len ? DupN(p, len) : ".";
    U8 *cand = StrPrint(NULL, "%s/%s", dir, name);
    if (access(cand, 1) == 0) return cand;   /* X_OK */
    if (!end) break;
    p = end + 1;
  }
  return NULL;
}

U0 Setup(U8 *argv0)
{
  U8 *self_dir = NULL;
  if (!StrFirstOcc(argv0, "/")) argv0 = OnPath(argv0);
  if (argv0) {
    U8 *self = realpath(argv0, NULL);
    if (self) {
      self_dir = Dup(self);
      *StrLastOcc(self_dir, "/") = '\0';
    }
  }
  U8 *hcc = "hcc";
  if (self_dir) {
    U8 *beside = StrPrint(NULL, "%s/hcc", self_dir);
    if (Exists(beside)) hcc = Q(beside);
  }
  ark_hcc = EnvOr("ARK_HCC", hcc);
  ark_cc = EnvOr("ARK_CC", "cc");
  U8 *home = getenv("HOME");
  ark_home = EnvOr("ARK_HOME", StrPrint(NULL, "%s/.ark", home ? home : "."));
  U8 *registry = NULL;
  if (self_dir) registry = StrPrint(NULL, "%s/../share/ark/covenants", self_dir);
  ark_registry = EnvOr("ARK_REGISTRY", registry);
  ark_darwin = System("test \"$(uname)\" = Darwin") == 0;
}

I32 Main(I32 argc, U8 **argv)
{
  Setup(argv[0]);
  if (argc < 2 || !StrCmp(argv[1], "-h") || !StrCmp(argv[1], "--help") ||
      !StrCmp(argv[1], "help")) {
    Usage();
    return argc < 2;
  }
  U8 *cmd = argv[1];
  if (!StrCmp(cmd, "--version")) {
    "ark %s\n", ARK_VERSION;
    return 0;
  }
  if (argc < 3) {
    Usage();
    return 2;
  }

  if (!StrCmp(cmd, "new")) {
    New(argv[2]);
    return 0;
  }
  if (!StrCmp(cmd, "info")) {
    Info(CovenantLoad(argv[2]));
    return 0;
  }
  if (!StrCmp(cmd, "fetch")) {
    for (I64 i = 2; i < argc; i++) Fetch(CovenantLoad(argv[i]));
    return 0;
  }
  if (!StrCmp(cmd, "build")) {
    Bool opt = FALSE;
    U8 *out = NULL, *pkg = NULL;
    for (I64 i = 2; i < argc; i++) {
      if (!StrCmp(argv[i], "-O")) opt = TRUE;
      else if (!StrCmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
      else if (!pkg) pkg = argv[i];
      else Die("build: one package at a time");
    }
    if (!pkg) Die("build: which package?");
    "built %s\n", Build(CovenantLoad(pkg), opt, out);
    return 0;
  }
  if (!StrCmp(cmd, "run")) {
    I64 first = argc;
    if (argc > 3) {
      if (StrCmp(argv[3], "--")) Die("run: arguments go after --");
      first = 4;
    }
    return RunPkg(CovenantLoad(argv[2]), argc, argv, first);
  }
  if (!StrCmp(cmd, "judge") || !StrCmp(cmd, "baptize")) {
    Bool judge = !StrCmp(cmd, "judge");
    Bool also_judge = FALSE;
    for (I64 i = 2; i < argc; i++)
      if (!StrCmp(argv[i], "--judge")) also_judge = TRUE;
    I64 pass = 0, fail = 0;
    for (I64 i = 2; i < argc; i++) {
      if (!StrCmp(argv[i], "--judge")) continue;
      Covenant *cov = CovenantLoad(argv[i]);
      Bool ok = judge ? Judge(cov) : Baptize(cov, also_judge);
      if (ok) pass++; else fail++;
    }
    if (judge || also_judge)
      "%s: %d passed, %d failed\n", judge ? "judge" : "baptize", pass, fail;
    return fail != 0;
  }
  Usage();
  return 2;
}
