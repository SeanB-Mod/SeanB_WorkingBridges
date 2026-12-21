-- Exercise the shipping persistence and topology code with a straight chain
-- and an ordinary connection beyond the last bridge.
local count,removed,output=0,nil,{}
local civil={}
function civil:IsConnection(id) return id~=removed and id>=1 and id<=count+1 end
function civil:GetConnectionJunctions(id) return id,id+1 end
function civil:GetJunctionConnections(id)
 local links={}
 if self:IsConnection(id-1) then links[id-1]=id-1 end
 if self:IsConnection(id) then links[id]=id+1 end
 return links
end
local element='PAT_Small_Bridge_Element'
function civil:GetConnectionNetworkElementWidth(id) return 1,element,4 end
function civil:GetConnectionLength() return 4 end
local function point(i)
 return {GetX=function()return 4*i end,GetY=function()return 0 end,GetZ=function()return 0 end}
end
function civil:GetConnectionBezierPositionXZ(i,t) return point(i+t) end
local function identity(_,id)return id end
local world={civileng=civil,worldserialisation={LoadEntityID=identity,SaveEntityID=identity}}
api={debug={Trace=print,AddCrashAnnotationString=function(k,v)output[k]=v end},
 world={GetWorldAPIs=function()return world end},
 transform={CalculateWorldTransform=function(i)return {GetPos=function()return point(i)end}end}}
module=function()return {}end
local nav=dofile('lua/Main.ovl/floatingpaths.navigationaudit.lua')
require=function(k)
 if k=='FloatingPaths.BridgeTool' then return {HookBuildingMode=function()end} end
 if k=='FloatingPaths.AnchorDiagnostic' then return {HybridBuildingHook=function()end} end
 if k=='Common.tableplus' then return table end
 if k=='FloatingPaths.NavigationAudit' then return nav end
 return {}
end
local db=dofile('lua/Main.ovl/database.floatingpathsprobeluadatabase.lua')
local committed,label=0,nil
api.ui2={GetDataStoreContext=function()return {}end,SetDataStoreElement=function(_,key,v)if key=='label' then label=v end end}
local mode={GetElement=function()return element end,IsStraightLineMode=function()return true end,
 _TryCommitPreview=function()committed=committed+1;return true end,_CancelPreview=function()end}
db.AddLuaHooks(function(name,hook)if name=='Editors.Building.BuildingMode' then hook(mode)end end)
for _,n in ipairs({1,128,129,256,257,512,513})do
 count=n;removed=nil;output={}
 local records={}
 for i=1,n do records[i]={entity=i,element=element,geometry={4*i,0,0,4*i+4,0,0,2}} end
 db.OnWorldLoad({FloatingPathsGuestDecks={schema=1,status='complete',spans=records}})
 local spans=assert(output['FloatingPathsGuestSpans/v1'])
 if n>512 then assert(spans=='FP10\nEND 0\n')
 else
  assert(spans:find('END '..n..'\n',1,true))
  local network=assert(output['FloatingPathsNavigation/v1'])
  assert(network:find('NETWORK_END complete '..(n+1)..'\n',1,true))
  assert(output['FloatingPathsGuestTopology/v1']:find('N '..n..' connection=',1,true))
  local save={};db.OnWorldSave(save)
  assert(#save.FloatingPathsGuestDecks.spans==n)
  db.OnWorldLoad(save)
  assert(output['FloatingPathsGuestSpans/v1']==spans)
  if n==512 and arg[1] then
   for k,v in pairs({spans=spans,network=network})do
    local file=assert(io.open(arg[1]..'/'..k..'.txt','wb'));file:write(v);file:close()
   end
  end
  if n==512 then
   mode.tActiveData={undoPreview=1}
   assert(mode:_TryCommitPreview()==false and committed==0 and label:find('512'))
   mode:_CancelPreview()
   assert(label=='[FloatingPaths_BridgePath_Name]')
   mode.tActiveData={undoPreview=2,_fp69ReplacementEdits={oldKeys={['512']=true},
    records={{entity=512,element=element,civileng=civil,line='S 2048 0 0 2052 0 0 2'}}}}
   mode.tActiveData._fp69ReplacementEdits.transaction=mode.tActiveData
   assert(mode:_TryCommitPreview() and committed==1)
   db.OnWorldSave(save);assert(#save.FloatingPathsGuestDecks.spans==512)
  end
  removed=n;db.OnWorldSave(save)
  assert(#save.FloatingPathsGuestDecks.spans==n-1)
 end
end
print('PASS bridge save/load, deletion, path survey, growth boundaries and oversized save rejection')
