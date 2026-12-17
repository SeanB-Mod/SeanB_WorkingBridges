-- Correct the stock lifecycle dispatcher's Lua 5.3 main-thread yield test.
-- Loaded from this mod folder; no base archive or global persistent patch.
local g=_G
local M={}
local installed=false
function M.Install(main,co)
 if installed then return true end
 if g.type(main)~='table' or g.type(main.CallOnContentEx)~='function' or
    g.type(co)~='table' or g.type(co.isyieldable)~='function' or g.type(co.running)~='function' then return false end
 local original=main.CallOnContentEx
 main.CallOnContentEx=function(...)
  if co.isyieldable() then return original(...)end
  local running=co.running
  co.running=function()return nil end
  local result=g.table.pack(g.pcall(original,...))
  co.running=running
  if not result[1] then g.error(result[2],0)end
  return g.table.unpack(result,2,result.n)
 end
 installed=true;return true
end
return M
