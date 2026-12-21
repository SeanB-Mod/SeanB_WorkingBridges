api={debug={Trace=function()end,AddCrashAnnotationString=function()end}}
module=function()return {} end
local seen={}
require=function(name)
 seen[name]=true
 if name=="Common.tableplus" then return table end
 return {Install=function()end}
end
local db=dofile("lua/Main.ovl/database.floatingpathsprobeluadatabase.lua")
local hooks={}
db.AddLuaHooks(function(name) hooks[name]=true end)
db.Setup()
assert(hooks["Editors.Building.BuildingMode"] and hooks["Windows.MainHUD"])
assert(not seen["Editors.Terrain.TerrainEditMode"] and not hooks["Editors.Terrain.TerrainEditMode"])
print("Environment isolation test passed")
