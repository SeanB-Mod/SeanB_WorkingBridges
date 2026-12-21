-- Pure geometry and camera hook regression fixtures. No game scripts copied.
api={}
local camera=dofile('lua/Main.ovl/floatingpaths.camera.lua')
local function span(key,x,y,z,bx,by,bz,r,verified)
    return {key=key,verified=verified~=false,line=string.format('S %s %s %s %s %s %s %s',x,y,z,bx,by,bz,r)}
end
local function approx(a,b)assert(math.abs(a-b)<.001, tostring(a)..' ~= '..tostring(b))end
local function ravine(x,z)
    if x<0 or x>10 then return 4 end
    return -20
end
local records={span('flat',0,4,0,10,4,0,2),span('preview',0,20,0,10,20,0,2,false)}
camera.publish(records,{})
local h,s=camera.sample(5,0,4);approx(h,4);assert(s.key=='flat')
assert(not camera.sample(5,0,-20))
assert(not camera.sample(5,0,20))
local enter=camera.move(ravine,-1,0,4,nil,1,0)
assert(enter.touched and enter.surface and not enter.blocked);approx(enter.y,4)
local leave=camera.move(ravine,9,0,4,enter.surface,11,0)
assert(leave.touched and not leave.surface and not leave.blocked);approx(leave.y,4)
local edge=camera.move(ravine,5,0,4,s,5,3)
assert(edge.blocked and edge.surface and edge.z<=2);approx(edge.y,4)
local under=camera.move(ravine,3,0,-20,nil,7,0)
assert(not under.touched and not under.surface);approx(under.y,-20)
-- The final section must work even when the first 511 are out of range.
local many={}
for i=1,512 do many[i]=span(tostring(i),4*i,4,0,4*i+4,4,0,2) end
camera.publish(many,{})
local last,section=camera.sample(2050,0,4)
approx(last,4);assert(section.key=='512')
-- A single unusually long walk must not tunnel through the edge guard.
assert(camera.move(ravine,2050,0,4,section,2050,32).blocked)
local join512=camera.move(ravine,2050,0,4,section,2046,0)
assert(join512.surface and join512.surface.key=='511' and not join512.blocked)
-- Ramps, adjacent sections and overlapping decks.
camera.publish({span('ramp',0,4,0,10,9,0,2),span('join',10,9,0,14,9,0,2),span('upper',0,18,0,10,18,0,2)},{})
local ramp=camera.move(ravine,-1,0,4,nil,5,0)
approx(ramp.y,6.5);assert(ramp.surface.key=='ramp')
local join=camera.move(function() return -20 end,5,0,ramp.y,ramp.surface,13,0)
assert(join.surface.key=='join');approx(join.y,9)
local back=camera.move(function() return -20 end,13,0,9,join.surface,4,0)
assert(back.surface.key=='ramp');approx(back.y,6)
-- A rounded outside corner is covered only within its rendered sector.
camera.publish({span('a',0,4,0,10,4,0,2),span('b',10,4,0,10,4,10,2)},{
    {x=10,y=4,z=0,r=2,yaw=3*math.pi/4,angle=math.pi/2,key='corner'}
})
h,s=camera.sample(11,-1,4);approx(h,4);assert(s.key=='corner')
assert(not camera.sample(11,-2,4))
camera.clear();assert(not camera.sample(5,0,4))
-- Exercise the actual wrappers with stock-like call order, including its
-- second height query for the collision sweep's starting position.
local V={}
function V:new(x,y,z)return setmetatable({x=x,y=y,z=z},V)end
V.__index=V
V.__add=function(a,b)return V:new(a.x+b.x,a.y+b.y,a.z+b.z)end
function V:GetX()return self.x end
function V:GetY()return self.y end
function V:GetZ()return self.z end
local world={gameterrain={GetTerrainHeight=function(_,p)return ravine(p.x,p.z)end}}
local guest,baseCalls={},0
guest.GetBaseHeight=function(data,world,pos,movement)
    baseCalls=baseCalls+1
    return world.gameterrain:GetTerrainHeight(pos)
end
local collisionCalls=0
local enclosureTest,wall,otherObstacle,propShell=false,false,false,false
local sweepMasks={}
guest.SweepAndSlide=function(_,start,target,flags)
    collisionCalls=collisionCalls+1
    if not enclosureTest then assert(flags==1234);return target end
    sweepMasks[#sweepMasks+1]=flags
    if (wall and (flags&210)~=0) or (otherObstacle and (flags&1024)~=0) or (propShell and (flags&128)~=0) then return start end
    return target
end
guest.Advance=function(data,world,x,z)
    local start=data.tFinal.vCameraPos
    local proposed=V:new(x,start.y,z)
    local base=guest.GetBaseHeight(data,world,proposed,{})
    data.tGuestCamData.nPrevBaseHeight=base
    local originBase=guest.GetBaseHeight(data,world,start)
    data.tFinal.vCameraPos=guest.SweepAndSlide(1,V:new(start.x,originBase+1,start.z),V:new(x,base+1,z),1234,.75,3)
    return 'stock'
end
camera.publish(records,{})
assert(camera.install(guest,V));local installed=guest.Advance
assert(camera.install(guest,V) and guest.Advance==installed)
local function data(x,y,z,walkway)
    return {tGuestCamData={bWalkway=walkway,nPrevBaseHeight=y},tFinal={vCameraPos=V:new(x,y+1,z)},tDelta={vDisplace=V:new(0,0,0)}}
end
local view=data(-1,4,0,false)
assert(guest.Advance(view,world,1,0)=='stock')
approx(view.tFinal.vCameraPos.x,1);approx(view.tFinal.vCameraPos.y,5)
guest.Advance(view,world,5,3);assert(view.tFinal.vCameraPos.z<=2);approx(view.tFinal.vCameraPos.y,5)
local beneath=data(4,-20,0,false)
guest.Advance(beneath,world,5,0);approx(beneath.tFinal.vCameraPos.y,-19)
local walkway=data(-1,4,0,true)
guest.Advance(walkway,world,1,0);approx(walkway.tFinal.vCameraPos.y,-19)
local ground=data(-5,4,0,false)
guest.Advance(ground,world,-4,0);approx(ground.tFinal.vCameraPos.y,5)
assert(collisionCalls==5 and baseCalls==10)
-- An enclosure wall is passable only during a supported deck step.
-- The fallback preserves all unrelated collision bits.
enclosureTest,wall=true,true
local foundationHit=true
api.physics={Flag_Building=2,Flag_Wall=16,Flag_Fence=64,Flag_CameraObstacle=128,Flag_Dinosaur=1024}
api.spatial={Flag_Foundation_Lagoon=1,Flag_Foundation_Aviary=2,SphereQuery=function(_,radius,flags)
    assert(radius>=.75 and (flags==3 or flags==1))
    return foundationHit and {42} or {}
end}
view=data(4,4,0,false)
guest.Advance(view,world,5,0)
approx(view.tFinal.vCameraPos.x,5);approx(view.tFinal.vCameraPos.y,5)
assert(#sweepMasks==2 and sweepMasks[1]==1234 and sweepMasks[2]==1024)
-- The identical wall outside a lagoon or aviary keeps normal collision.
foundationHit=false;sweepMasks={};view=data(4,4,0,false)
guest.Advance(view,world,5,0);approx(view.tFinal.vCameraPos.x,4);assert(#sweepMasks==1)
-- Under the same deck and at an unsupported edge, no wall bypass applies.
foundationHit=true;sweepMasks={};beneath=data(4,-20,0,false)
guest.Advance(beneath,world,5,0);approx(beneath.tFinal.vCameraPos.x,4);assert(#sweepMasks==1)
sweepMasks={};view=data(4,4,0,false)
guest.Advance(view,world,4,3);assert(view.tFinal.vCameraPos.z<=2 and #sweepMasks==1)
-- A dinosaur still obstructs the alternate sweep.
otherObstacle=true;sweepMasks={};view=data(4,4,0,false)
guest.Advance(view,world,5,0);approx(view.tFinal.vCameraPos.x,4);assert(#sweepMasks==2)
-- The lagoon floor can be just beyond the blocked camera step and outside
-- the foundation sphere. Probe along the supported deck only.
foundationHit=false;otherObstacle=false;propShell=true
api.physics.Flag_CameraObstacle=nil
api.physics.Flag_Prop=128
api.physics.Flag_LagoonFloor=512
local rayCalls=0
api.physics.RayCast=function(physics,start,finish,mask,count)
    assert(physics==1 and mask==512 and count==1)
    assert(start.x==finish.x and start.z==finish.z and start.y>5 and finish.y<0)
    rayCalls=rayCalls+1
    return start.x>=9 and {{}} or {}
end
sweepMasks={};view=data(4,4,0,false)
guest.Advance(view,world,5,0)
approx(view.tFinal.vCameraPos.x,5);approx(view.tFinal.vCameraPos.y,5)
assert(rayCalls==4 and #sweepMasks==3 and sweepMasks[2]==1152 and sweepMasks[3]==1024)
-- A distant lagoon beyond a break in the deck does not exempt this wall.
camera.publish({span('short',0,4,0,6,4,0,2),span('far',8,4,0,12,4,0,2)},{})
sweepMasks={};view=data(4,4,0,false)
guest.Advance(view,world,5,0);approx(view.tFinal.vCameraPos.x,4);assert(#sweepMasks==1)
camera.publish(records,{})
-- A detected lagoon still respects collisions with moving actors.
otherObstacle=true;sweepMasks={};view=data(4,4,0,false)
guest.Advance(view,world,5,0);approx(view.tFinal.vCameraPos.x,4);assert(#sweepMasks==3)
-- No ray hit means the stock collision stays in effect.
api.physics.RayCast=function()return {} end
otherObstacle=false;sweepMasks={};view=data(4,4,0,false)
guest.Advance(view,world,5,0);approx(view.tFinal.vCameraPos.x,4);assert(#sweepMasks==1)
otherObstacle,wall,enclosureTest=false,false,false

camera.clear()
guest.Advance(view,world,5,0);approx(view.tFinal.vCameraPos.y,-19)
print('PASS first-person deck entry, safe exit, underpass, slope, overlap, rounded corner, edge, reset, enclosure wall bypass and stock collision/mode dispatch')
