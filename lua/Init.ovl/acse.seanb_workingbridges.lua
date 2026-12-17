-- ACSE TableChecker calls acse.<content-pack-name>.OnInit during Init loading.
-- Reserve helper-owned relay memory only. Do not activate any game hooks here.
local g=_G
local M={}
local attempted=false
function M.OnInit()
 if attempted then return end
 attempted=true
 local p=g.package
 local trace=g.api and g.api.debug and g.api.debug.Trace
 local function note(text)
  if g.type(trace)=='function' then g.pcall(trace,'FP148 early bootstrap: '..text)end
 end
 if g.type(p)~='table' or g.type(p.loadlib)~='function'then
  note('native loading unavailable; normal startup retained');return
 end
 local ok,reserve=g.pcall(p.loadlib,'Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll','FP_PrepareRelay')
 if not ok or g.type(reserve)~='function'then
  note('reservation entry unavailable; normal startup retained');return
 end
 -- Return slots are deliberately ignored: reservation is not activation.
 -- The native log records whether the reservation actually succeeded.
 local called=g.pcall(reserve,false,true)
 note(called and 'reservation entry called; activation deferred' or 'reservation call failed; normal startup retained')
end
return M
