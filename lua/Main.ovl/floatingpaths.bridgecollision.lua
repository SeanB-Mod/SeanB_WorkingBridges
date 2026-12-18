-- Native-managed bridge surface props: width-specific, shared by every style.
-- Collider half-length is on X and deck width on Z. Native placement aligns
-- the collider to the bridge surface. The corner module owns cosmetic fills.
local Collision={}
Collision.name='FP_Bridge_Collider_Small' -- Retain the existing prefab identity.
Collision.Register=function(add)
    local Vector3=require('Vector3')
    local sizes={{'Small',2.75},{'Medium',3.75},{'Large',4.75}}
    for _,size in ipairs(sizes)do
        add('FP_Bridge_Collider_'..size[1],{
            Components={
                Transform={},
                PhysicsBoxShape={HalfSize=Vector3:new(2.1,0.05,size[2])},
                PhysicsStaticObject={
                    PhysicsWorldEntity='/MainPhysicsWorld',PhysicsShapeEntity='.',
                    PhysicsShapeType='Box',ClassificationName='Prop',SurfaceName='PropStone',
                    ShapeOffset=Vector3:new(0,-0.045,0),ShapeRotationOffset=Vector3:new(0,0,0),
                    StartEnabled=true
                }
            }
        })
    end
end
-- Only verified, committed bridge spans can contribute a corner. No changes
-- to save data, ordinary paths, native paths or the existing deck colliders.
local Corner={}
local slices={150,135,120,90,60,45,30,15,8,4,2,1}
local models,active={},{}
local function mapStyles()
    for _,style in ipairs(require('FloatingPaths.BridgeStyleMap').entries) do
        if not style.invisible then
            local finish=style.bridge:match('_Bridge_(.-)_Element$') or 'Standard'
            models[style.bridge]='wb_corner_'..string.lower(finish)..'_'..style.width
        end
    end
end
function Corner.register(add)
    mapStyles()
    local vector=require("Vector3")
    for _,prefix in pairs(models) do
        for _,size in ipairs(slices) do
            local name=prefix..'_'..size
            -- The regular Model shader needs an instance colour provider.
            -- Expose both path overlay channels as spawn properties.
            add(name,{Properties={
                Deck0={Type="vector3",Default=vector:new(.18,.18,.18)},
                Deck1={Type="vector3",Default=vector:new(.18,.18,.18)}
            },Components={Transform={},Model={ModelName=name},
                InstanceFlexiColourData={Colour0={__property="Deck0"},
                    Colour1={__property="Deck1"},PermitBlack=true}}})
        end
    end
end
local function heading(x,z)
    if math.atan2 then return math.atan2(x,z) end
    return math.atan(x,z)
end
-- Rays point away from the shared endpoint. The unoccupied sector is
-- opposite their bisector. Sub-degree rounding is split across both seams.
function Corner.plan(a,b)
    local dx,dz=a.dx+b.dx,a.dz+b.dz
    if dx*dx+dz*dz<1e-9 then return {} end
    local turn=math.acos(math.max(-1,math.min(1,-a.dx*b.dx-a.dz*b.dz)))
    if turn>math.pi-1e-5 then return {} end
    local n=math.ceil(math.deg(turn)-.0001)
    local theta=heading(-dx,-dz)-math.rad(n/2)
    local plan={}
    for _,size in ipairs(slices) do
        while n>=size do
            plan[#plan+1]={size=size,yaw=theta+math.rad(size/2)}
            n=n-size;theta=theta+math.rad(size)
        end
    end
    return plan
end
local Camera=require('FloatingPaths.Camera')
local function ends(civil,rec,groups)
    if not rec.verified or civil:IsConnection(rec.entity)~=true then return end
    -- Resurfacing can keep the same connection ID and span coordinates.
    -- Use the live style even when no new span message was necessary.
    local _,element,width=civil:GetConnectionNetworkElementWidth(rec.entity)
    local prefix=models[element]
    if not prefix or type(width)~='number' then return end
    local a,b=civil:GetConnectionJunctions(rec.entity)
    if not a or not b or a==b or not civil:IsJunction(a) or not civil:IsJunction(b) then return end
    local p=api.transform.CalculateWorldTransform(a):GetPos()
    local vals={}
    for v in rec.line:gmatch('%S+') do if v~='S' then vals[#vals+1]=tonumber(v) end end
    if #vals~=7 then return end
    local function near(i)return (p:GetX()-vals[i])^2+(p:GetZ()-vals[i+2])^2 end
    if near(4)<near(1) then a,b=b,a end
    local function insert(j,i,k)
        local x,y,z=vals[i],vals[i+1],vals[i+2]
        local dx,dz=vals[k]-x,vals[k+2]-z
        local len=math.sqrt(dx*dx+dz*dz)
        if len<.5 then return end
        local key=tostring(j)
        local g=groups[key] or {}
        groups[key]=g
        g[#g+1]={id=j,connection=rec.entity,key=rec.key,x=x,y=y,z=z,dx=dx/len,dz=dz/len,r=width/2,prefix=prefix}
    end
    insert(a,1,4);insert(b,4,1)
end
-- Read the placed connection, never the colour currently selected in the UI.
local function palette(civil,a)
    if not civil.GetFlexiColours then return nil,'' end
    local ok,c=pcall(civil.GetFlexiColours,civil,a.connection)
    if not ok or not c or not c[1] then return nil,'' end
    local first,second=c[1],c[2] or c[1]
    local function rgb(v)
        return string.format('/%.6f,%.6f,%.6f',v:GetX(),v:GetY(),v:GetZ())
    end
    return {Deck0=first,Deck1=second},rgb(first)..rgb(second)
end
local function desired(civil,records)
    if not next(models) then mapStyles() end
    local groups,want={},{}
    for _,rec in ipairs(records) do ends(civil,rec,groups) end
    for id,g in pairs(groups) do
        if #g==2 then
            local a,b=g[1],g[2]
            local neighbours=civil:GetJunctionConnections(a.id) or {}
            local count=0
            for k in pairs(neighbours) do
                if tostring(k)==a.key or tostring(k)==b.key then count=count+1 else count=-10 end
            end
            if count==2 and (a.x-b.x)^2+(a.z-b.z)^2<.0025 and math.abs(a.y-b.y)<.05 then
                -- At a width transition keep the fill inside both supported radii.
                if b.r<a.r or (a.r==b.r and b.key<a.key) then a,b=b,a end
                local pieces=Corner.plan(a,b)
                local props,stamp
                if #pieces>0 then props,stamp=palette(civil,a) end
                for i,v in ipairs(pieces) do
                    local name=a.prefix..'_'..v.size
                    local key=string.format('%s/%d/%s/%.5f/%.4f/%.4f/%.4f',id,i,name,v.yaw,a.x,a.y,a.z)
                    want[key..stamp]={name=name,yaw=v.yaw,size=v.size,p=a,props=props,
                        label=string.format('WB8Join_%.2f_%.2f_%.2f_%d',a.x,a.y,a.z,i):gsub('%.','p'):gsub('-','m')}
                end
            end
        end
    end
    return want
end
local previous,events=nil,0
local function trace(message)
    if events<150 and api.debug and api.debug.AddCrashAnnotationString then
        events=events+1
        pcall(api.debug.AddCrashAnnotationString,'WorkingBridges/Corner8',message)
    end
end
local function valid(id)
    return id~=nil and id~=false and id~=true and id~=0
end
local function lookup(entity,label)
    if not entity.FindEntityByName then return end
    local ok,id=pcall(entity.FindEntityByName,label)
    if ok and valid(id) then return id end
end
local retired={}
function Corner.reset()
    if next(active) then trace('world reset with active pieces') end
    active={};previous=nil;retired={}
    Camera.clear()
end
local seenSources={}
local publishedCameraCorners={}
local function sync(records,source)
    if source and not seenSources[source] then
        seenSources[source]=true
        trace('first '..source..' records='..#records)
    end
    local entity=api.entity
    if not entity or not entity.InstantiatePrefab or not entity.DestroyEntity then return end
    local civil=api.world.GetWorldAPIs().civileng
    if not civil then return end
    -- Edits may recreate the native junction and change its ID. Keep one
    -- model per physical position and sector index until removal completes.
    for label,old in pairs(retired) do
        local found=lookup(entity,label)
        if not found then
            trace('gone '..label);retired[label]=nil
        elseif found==old.id then
            old.attempts=old.attempts+1
            if old.attempts==3 or old.attempts==9 then
                local ok,result=pcall(entity.DestroyEntity,found)
                trace('still present '..label..' retry='..tostring(ok)..' '..tostring(result))
            end
        end
    end
    local want=desired(civil,records)
    local n,m=0,0
    for _ in pairs(active) do n=n+1 end
    for _ in pairs(want) do m=m+1 end
    local state='records='..#records..' active='..n..' desired='..m
    if state~=previous or source=='commit' or source=='edit' then
        trace(tostring(source)..' '..state);previous=state
    end
    local pending={}
    for key,part in pairs(active) do
        if not want[key] then
            local named=lookup(entity,part.label)
            local id=named or part.id
            if valid(id) then
                -- Standalone models are unparented. Remove the old mesh from
                -- the render plane before deferred destruction. Only move
                -- a model identified by its unique mod-owned name.
                local moved=false
                if named==id and part.hide and api.transform.SetTransform then
                    moved=pcall(api.transform.SetTransform,id,part.hide)
                end
                local ok,result=pcall(entity.DestroyEntity,id)
                trace('remove '..part.label..' id='..tostring(id)..' named='..tostring(named)..' moved='..tostring(moved)..' ok='..tostring(ok)..' result='..tostring(result))
                if ok and result~=false then
                    if lookup(entity,part.label)==id then retired[part.label]={id=id,attempts=0} end
                    active[key]=nil
                end
            else trace('unresolved '..part.label) end
            if active[key] then pending[part.slot]=true end
        else pending[part.slot]=true end
    end
    for key,w in pairs(want) do
        -- A still-registered model blocks spawning another in its slot.
        if not active[key] and not pending[w.label] and not retired[w.label] then
            local vector=require('Vector3')
            local quat=require('Quaternion')
            local p=w.p
            local tr=api.transform.CalculateWorldTransform(p.id):WithPos(vector:new(p.x,p.y,p.z))
            tr=tr:WithOr(quat.FromAxisAngle(vector.YAxis,w.yaw))
            local dir=tr:ToWorldDir(vector:new(0,0,1))
            if dir:GetX()*math.sin(w.yaw)+dir:GetZ()*math.cos(w.yaw)<.99 then
                tr=tr:WithOr(quat.FromAxisAngle(vector.YAxis,-w.yaw))
            end
            local label=w.label
            local found=lookup(entity,label)
            if found then
                -- Reconcile a surviving named entity after a registry reset.
                local ok,result=pcall(entity.DestroyEntity,found)
                trace('orphan '..label..' id='..tostring(found)..' result='..tostring(result))
                if ok and result~=false then retired[label]={id=found,attempts=0} end
            else
                local id=entity.InstantiatePrefab(w.name,label,nil,tr,nil,false,w.props)
                local hide=api.transform.CalculateWorldTransform(p.id):WithPos(vector:new(p.x,p.y-256,p.z))
                trace('spawn '..label..' '..w.name..' id='..tostring(id)..' key='..key)
                active[key]={id=id,label=label,slot=label,hide=hide}
            end
            pending[label]=true
        end
    end
    publishedCameraCorners={}
    for key,w in pairs(want) do
        if active[key] then
            local p=w.p
            publishedCameraCorners[key]={x=p.x,y=p.y,z=p.z,r=p.r,yaw=w.yaw,angle=math.rad(w.size),key=p.key}
        end
    end
end
function Corner.publish(records,source)
    local ok,err=pcall(sync,records,source)
    if not ok then trace('error '..tostring(err)) end
    Camera.publish(records,ok and publishedCameraCorners or {})
    if #records>0 then
        local loaded,guest=pcall(require,'Components.Cameras.GuestCamera')
        if not loaded then
            cameraTrace('camera module unavailable')
        elseif not Camera.install(guest,require('Vector3')) then
            cameraTrace('camera method layout unavailable')
        end
    end
end
Corner.clearCamera=Camera.clear
Collision.Corner=Corner

return Collision
