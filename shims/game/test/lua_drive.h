// A script of the game's, driven: the game's scripts (Guitarcade, the lessons, the menus) are modules of handlers that
// the engine calls, and call the engine themselves. So here a stand-in answers for every name nobody has, by a count of
// its own; then every function the script leaves behind is called, twice, and what it asked of the engine, returned or
// failed with is the outcome. The same Lua says the same, to the last letter.
#ifndef RS_GAME_LUA_DRIVE_H
#define RS_GAME_LUA_DRIVE_H

#include <stdlib.h>
#include <string.h>

static const char k_lua_drive[] =
    "local type, tostring, pcall, rawget, rawset, setmetatable, pairs, ipairs, format, loadstring, sethook =\n"
    "  type, tostring, pcall, rawget, rawset, setmetatable, pairs, ipairs, string.format, loadstring, debug.sethook\n"
    "local sort, concat = table.sort, table.concat\n"
    "local log, calls, size = {}, 0, 0\n"
    "local names = setmetatable({}, {__mode = 'k'})\n"
    "local function say(v)\n"  // (no addresses)
    "  local t = type(v)\n"
    "  if t == 'number' then return format('%.14g', v) elseif t == 'string' then return format('%q', v) end\n"
    "  if t == 'table' then return names[v] or 'table' end\n"
    "  return t == 'boolean' and tostring(v) or t\n"
    "end\n"
    "local function text(v) return names[v] or (type(v) == 'table' or type(v) == 'function') and type(v) or tostring(v) end\n"
    "local function note(what, ...)\n"
    "  if size > 400000 then return end\n"
    "  local n = select('#', ...)\n"
    "  for i = 1, n < 8 and n or 8 do what = what .. ' ' .. say((select(i, ...))) end\n"
    "  log[#log + 1] = what\n"
    "  size = size + #what\n"
    "end\n"
    "local stand_in = {}\n"
    "local function new(name)\n"
    "  local s = setmetatable({}, stand_in)\n"
    "  names[s] = name\n"
    "  return s\n"
    "end\n"
    "local function answer(name)\n"
    "  calls = calls + 1\n"
    "  local k = calls % 9\n"
    "  if k < 3 then return calls % 101 / 8 elseif k == 3 then return 'a,b[1] (' .. calls .. ') = %x'\n"
    "  elseif k == 4 then return true elseif k == 5 then return nil elseif k == 6 then return calls\n"
    "  elseif k == 7 then return {calls, 'two', 3.5, x = 1, y = 2, z = calls} end\n"
    "  return new(#name < 40 and name .. '()' or name)\n"
    "end\n"
    "function stand_in.__index(s, k)\n"
    "  local v = new(names[s] .. '.' .. say(k))\n"
    "  rawset(s, k, v)\n"
    "  return v\n"
    "end\n"
    "function stand_in.__call(s, ...) note(names[s], ...) return answer(names[s]) end\n"
    "local function number() calls = calls + 1 return calls % 17 - 4 end\n"
    "for _, k in ipairs{'add', 'sub', 'mul', 'div', 'mod', 'pow', 'unm'} do stand_in['__' .. k] = number end\n"
    "function stand_in.__concat(a, b) return text(a) .. text(b) end\n"
    "function stand_in.__lt() calls = calls + 1 return calls % 2 == 0 end\n"
    "stand_in.__le, stand_in.__eq = stand_in.__lt, stand_in.__lt\n"
    "math.randomseed(1)\n"
    "local clock = 0\n"
    "os = {time = function() clock = clock + 1 return 1e9 + clock end, clock = function() clock = clock + 1 return clock / 64 end,\n"
    "      date = function() return '01/02/14 03:04:05' end}\n"
    "function print(...) note('print', ...) end\n"
    "function require(name) note('require', name) end\n"
    "function collectgarbage(what) note('collectgarbage', what) return 0 end\n"
    "function _G.tostring(v) return text(v) end\n"
    "dofile, loadfile, newproxy = nil\n"
    "debug = {traceback = function(m) return m end, getinfo = function() return {currentline = 1, short_src = 'x'} end}\n"
    "local had = {}\n"
    "for k in pairs(_G) do had[k] = true end\n"
    "setmetatable(_G, {__index = function(t, k)\n"
    "  local v = new(text(k))\n"
    "  rawset(t, k, v)\n"
    "  had[k] = true\n"
    "  return v\n"
    "end})\n"
    "local function enough() error('enough', 0) end\n"
    "local function try(name, f, ...)\n"
    "  sethook(enough, '', 300000)\n"  // (instructions, the same in both)
    "  local r = {pcall(f, ...)}\n"
    "  sethook()\n"
    "  note(name .. ':', r[1], r[2], r[3], r[4])\n"
    "end\n"
    "local f, why = loadstring(source, '=script')\n"
    "if not f then return why end\n"
    "try('script', f)\n"
    "local list, seen = {}, {}\n"
    "local function gather(name, t, deep)\n"
    "  if seen[t] or names[t] or t == _G and deep > 0 then return end\n"
    "  seen[t] = true\n"
    "  for k, v in pairs(t) do\n"
    "    if type(k) == 'string' and not (t == _G and had[k]) and k ~= '_M' and k ~= '_PACKAGE' then\n"
    "      if type(v) == 'function' then list[#list + 1] = {name .. k, v}\n"
    "      elseif type(v) == 'table' and deep < 3 then gather(name .. k .. '.', v, deep + 1) end\n"
    "    end\n"
    "  end\n"
    "end\n"
    "gather('', _G, 0)\n"
    "sort(list, function(a, b) return a[1] < b[1] end)\n"
    "note('functions', #list)\n"
    "for round = 1, 2 do\n"
    "  for i, f in ipairs(list) do\n"
    "    if round == 1 then try(f[1], f[2], new('self'), 'a,b[1];c=2', i, {i, 2, x = 3})\n"
    "    else try(f[1], f[2], i / 4, new('other'), 'text ' .. i, true) end\n"
    "  end\n"
    "end\n"
    "return concat(log, '\\n')\n";

// The driven form of a script, malloc'd
static char *lua_driven(const char *script) {
  static const char k_open[] = "local source = [==========[\n", k_close[] = "]==========]\n";
  char *s = malloc(sizeof k_open + strlen(script) + sizeof k_close + sizeof k_lua_drive);
  strcpy(s, k_open), strcat(s, script), strcat(s, k_close), strcat(s, k_lua_drive);
  return s;
}
#endif
