// Lua: the scripting language, interpreter core and standard library
Name("lua");
Version("5.4.7");
About("the Lua 5.4 interpreter as a library");
Source("https://github.com/lua/lua.git",
       "1ab3208a1fceb12fca8f24ba57d6e13c5bff15e3");
C("lapi.c lcode.c lctype.c ldebug.c ldo.c ldump.c lfunc.c lgc.c llex.c");
C("lmem.c lobject.c lopcodes.c lparser.c lstate.c lstring.c ltable.c");
C("ltm.c lundump.c lvm.c lzio.c");
C("lauxlib.c lbaselib.c lcorolib.c ldblib.c liolib.c lmathlib.c");
C("loadlib.c loslib.c lstrlib.c ltablib.c lutf8lib.c linit.c");
Test(Mine("test.c"));
Timeout(300);
