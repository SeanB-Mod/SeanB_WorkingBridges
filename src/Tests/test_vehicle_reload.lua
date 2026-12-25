local bridge=dofile("lua/Main.ovl/floatingpaths.anchordiagnostic.lua")
local records={}
local calls=0
local flow={}
function flow:CanGetToAnyNavDestinationForFoundation(uid,target,owner,cb)
 assert(self==flow);calls=calls+1;cb(true)
end
package.loadlib=function()return function()return false end end
local base={Advance=function()end}
function base:_CheckTargetComplexStructureIsAccessible()
 self.tWorldAPIs.flowmotion:CanGetToAnyNavDestinationForFoundation(1,2,self,function(ok)self.reached=ok end)
 return 91,nil,92
end
local actor=setmetatable({entityID=1,tWorldAPIs={flowmotion=flow},bHasState=true},{__index=base})
bridge.HybridFoundationHook(base,{debug={AddCrashAnnotationString=function()end}},function()return records end)
local x,y,z=actor:_CheckTargetComplexStructureIsAccessible()
assert(x==91 and y==nil and z==92 and calls==1 and actor.reached)
records={{}};actor.reached=false;actor:_CheckTargetComplexStructureIsAccessible()
assert(calls==1 and not actor.reached);actor:Advance();assert(calls==2 and actor.reached)
records={};actor:_CheckTargetComplexStructureIsAccessible();assert(calls==3)
print("PASS foundation on empty park, bridge placement, deletion")

-- Reload regression. A restored task receives no Advance while waiting.
records={{}}
local fns={}
function flow:CanGetToAnyNavDestinationForFoundation(uid,target,owner,cb)
 fns[#fns+1]=cb
end
local api={debug={AddCrashAnnotationString=function()end}}
local function ticks(n)for i=1,n do bridge.HybridTick(records,api)end end
actor.reached=false
actor:_CheckTargetComplexStructureIsAccessible()
ticks(7);assert(#fns==0)
ticks(20);assert(#fns==1)
bridge.HybridDriverReset(api)
fns[1](true);assert(not actor.reached)
actor:_CheckTargetComplexStructureIsAccessible()
ticks(10);assert(#fns==2)
actor:Advance();assert(#fns==2)
fns[2](true);assert(actor.reached)
print('PASS delayed owner, HUD recovery, no double submission, late previous-world callback')
