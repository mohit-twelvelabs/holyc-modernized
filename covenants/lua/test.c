/* Runs a Lua program through the embedding API: closures, tables,
 * metatables, coroutines, string patterns, integer and float maths,
 * errors caught with pcall, and a C function called from Lua */
#include <stdio.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

static int c_add(lua_State *L) {
    lua_Integer a = luaL_checkinteger(L, 1), b = luaL_checkinteger(L, 2);
    lua_pushinteger(L, a + b);
    return 1;
}

static const char *program =
    "local function fib(n) if n < 2 then return n end return fib(n-1) + fib(n-2) end\n"
    "print('fib', fib(20))\n"
    "local t = {} for i = 1, 10 do t[#t+1] = i * i end\n"
    "print('squares', table.concat(t, ','))\n"
    "table.sort(t, function(a, b) return a > b end)\n"
    "print('sorted', t[1], t[10])\n"
    "local V = {} V.__index = V\n"
    "V.__add = function(a, b) return setmetatable({x=a.x+b.x}, V) end\n"
    "V.__tostring = function(v) return 'V(' .. v.x .. ')' end\n"
    "print('meta', tostring(setmetatable({x=2}, V) + setmetatable({x=3}, V)))\n"
    "local co = coroutine.wrap(function(a) for i = 1, 3 do a = coroutine.yield(a * i) end return 'done' end)\n"
    "print('co', co(2), co(5), co(7), co(0))\n"
    "print('gsub', (string.gsub('hello world from lua', '(%w+)', '<%1>')))\n"
    "print('find', string.find('the quick brown fox', 'qu(%a+)'))\n"
    "print('fmt', string.format('%5.2f|%d|%x|%s|%q', 3.14159, 42, 255, 'x', 'a\\nb'))\n"
    "print('int', 7 // 2, 7 % 3, 2^10, 1 << 40, math.maxinteger, math.type(1), math.type(1.0))\n"
    "print('float', 7 / 2, math.floor(-3.5), math.sqrt(2), 0.1 + 0.2 == 0.3)\n"
    "print('pcall', select(2, pcall(function() error({code = 7}) end)).code)\n"
    "print('pcall2', select(2, pcall(function() local x = nil; return x.y end)))\n"
    "print('cadd', c_add(40, 2))\n"
    "local s = 0 for k, v in pairs({a=1, b=2, c=3}) do s = s + v end print('pairs', s)\n"
    "print('utf8', utf8.char(72, 228, 8364), utf8.len('h\\u{e4}\\u{20ac}'))\n"
    "local big = {} for i = 1, 20000 do big[i] = tostring(i) end collectgarbage() print('gc', #big, big[12345])\n"
    "print('goto') do local i = 0 ::top:: i = i + 1 if i < 3 then goto top end print(i) end\n";

int main(void) {
    lua_State *L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "c_add", c_add);
    if (luaL_dostring(L, program) != LUA_OK) {
        printf("error: %s\n", lua_tostring(L, -1));
        lua_close(L);
        return 1;
    }
    lua_close(L);
    return 0;
}
