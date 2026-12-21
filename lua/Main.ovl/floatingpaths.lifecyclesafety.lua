-- Correct the stock lifecycle dispatcher's Lua 5.3 main-thread yield test.
-- The stock dispatcher is wrapped for the Lua state's lifetime. This
-- prevents an attempt to yield on the main thread after a slow callback.
-- If Lua exposes stack inspection, scope the temporary running() override
-- to calls from that dispatcher. Restore it on every return or error.
local g=_G
local M={}
local installed=false
function M.Install(main,co)
 if installed then return true end
 if g.type(main)~='table' or g.type(main.CallOnContentEx)~='function' or
    g.type(co)~='table' or g.type(co.isyieldable)~='function' or g.type(co.running)~='function' then return false end
 local original=main.CallOnContentEx
 -- Only recognise helpers defined inside this dispatcher. An arbitrary
 -- callback on the same stack must still see the real coroutine.
 local function nested(caller,owner)
  return caller and owner and owner.linedefined and owner.linedefined>0 and
   caller.source==owner.source and caller.linedefined>owner.linedefined and
   caller.lastlinedefined<owner.lastlinedefined
 end
 main.CallOnContentEx=function(...)
  if co.isyieldable() then return original(...)end
  local running=co.running
  local getinfo=g.debug and g.debug.getinfo
  if g.type(getinfo)=='function' then
   local owner=getinfo(original,'S')
   co.running=function(...)
    if co.isyieldable() then return running(...) end
    for depth=2,8 do
     local caller=getinfo(depth,'fS')
     if caller and caller.func==original then return nil end
     if not nested(caller,owner) then break end
    end
    return running(...)
   end
  else
   -- Some game Lua environments omit debug.getinfo. Retain the proven
   -- main-thread workaround in that environment.
   co.running=function(...)
    local thread,isMain=running(...)
    if not isMain then return thread,isMain end
    return nil
   end
  end
  local result=g.table.pack(g.pcall(original,...))
  co.running=running
  if not result[1] then g.error(result[2],0)end
  return g.table.unpack(result,2,result.n)
 end
 installed=true;return true
end
return M
