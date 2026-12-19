-- the Lua workload of run.sh: calls, tables, strings, floats
local function fib(n) if n < 2 then return n end return fib(n-1) + fib(n-2) end
local t = {}
for i = 1, 600000 do t[i] = tostring(i) .. "x" end
table.sort(t)
local s = 0
for i = 1, 20000000 do s = s + (i % 7) * 0.5 end
local parts = {}
for w in string.gmatch(string.rep("alpha beta gamma ", 100000), "%a+") do
  parts[#parts + 1] = w:upper()
end
local m = {}
for i = 1, 200000 do m["k" .. (i % 5000)] = (m["k" .. (i % 5000)] or 0) + i end
print(fib(30), #t, t[1], s, #parts, m.k42)
