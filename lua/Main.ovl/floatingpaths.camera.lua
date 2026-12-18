-- First-person guest camera integration. The stock camera continues to own
-- input, rotation, crouching, water height, park boundaries and physics.
-- Only the verified deck support and unsafe lateral exit are supplied here.
local Camera={}
local function heading(x,z)
    if math.atan2 then return math.atan2(x,z) end
    return math.atan(x,z)
end
local surfaces={}
local cameraBindings=setmetatable({}, {__mode='k'})
local cameraEvents=0
local noticed={}
local frameContext
local maxStep=.5
local function cameraTrace(message)
    if noticed[message] then return end
    noticed[message]=true
    if cameraEvents<32 and api and api.debug and api.debug.AddCrashAnnotationString then
        cameraEvents=cameraEvents+1
        pcall(api.debug.AddCrashAnnotationString,'WorkingBridges/Corner8','first-person '..message)
    end
end

function Camera.clear()
    surfaces={}
    frameContext=nil
    cameraEvents=0
    noticed={}
end

-- Record coordinates are in the same order and units as native deck support.
-- Corner sectors are published only for models in the current verified set.
function Camera.publish(records,corners)
    local nextSurfaces={}
    for _,record in ipairs(records) do
        if record.verified then
            local g={}
            for value in record.line:gmatch('%S+') do
                if value~='S' then g[#g+1]=tonumber(value) end
            end
            if #g==7 and g[7]>0 then
                local dx,dz=g[4]-g[1],g[6]-g[3]
                local length=dx*dx+dz*dz
                if length>.0001 then
                    nextSurfaces[#nextSurfaces+1]={x=g[1],y=g[2],z=g[3],
                        dx=dx,dz=dz,dy=g[5]-g[2],length=length,r=g[7],
                        key=record.key}
                end
            end
        end
    end
    for _,sector in pairs(corners or {}) do
        nextSurfaces[#nextSurfaces+1]={x=sector.x,y=sector.y,z=sector.z,r=sector.r,
            yaw=sector.yaw,angle=sector.angle,key=sector.key}
    end
    surfaces=nextSurfaces
end

local function surfaceHeight(surface,x,z)
    local dx,dz=x-surface.x,z-surface.z
    if surface.angle then
        if dx*dx+dz*dz>surface.r*surface.r+.0001 then return end
        if dx*dx+dz*dz<.000001 then return surface.y end
        local angle=heading(dx,dz)
        local difference=(angle-surface.yaw+math.pi)%(2*math.pi)-math.pi
        if math.abs(difference)<=surface.angle/2+.0001 then return surface.y end
        return
    end
    local amount=(dx*surface.dx+dz*surface.dz)/surface.length
    if amount<-.00001 or amount>1.00001 then return end
    local sideways=dx*surface.dz-dz*surface.dx
    if sideways*sideways>surface.r*surface.r*surface.length+.0001 then return end
    return surface.y+math.max(0,math.min(1,amount))*surface.dy
end

-- Select the same deck on a slope, or the nearest surface within a safe
-- step from the previous support. A high bridge overhead does not attract
-- the camera up from the ground.
function Camera.sample(x,z,reference,preferred)
    local best,bestHeight,delta=nil,nil,maxStep+.0001
    for _,surface in ipairs(surfaces) do
        local height=surfaceHeight(surface,x,z)
        if height then
            if surface==preferred then return height,surface end
            local d=math.abs(height-reference)
            if d<delta then best,bestHeight,delta=surface,height,d end
        end
    end
    return bestHeight,best
end

-- Check the entire requested movement in small steps. Native terrain
-- movement retains its normal rules until a verified deck is reached.
-- The last accepted point is used if a step would leave the deck over a drop.
function Camera.move(terrain,fromX,fromZ,startHeight,startSurface,toX,toZ)
    local dx,dz=toX-fromX,toZ-fromZ
    local distance=math.sqrt(dx*dx+dz*dz)
    local steps=math.max(1,math.ceil(distance/.25))
    if steps>64 then
        if not startSurface then return {x=toX,z=toZ,y=terrain(toX,toZ),touched=false} end
        return {x=fromX,z=fromZ,y=startHeight,surface=startSurface,touched=true,blocked=true}
    end
    local last={x=fromX,z=fromZ,y=startHeight,surface=startSurface,touched=startSurface~=nil}
    for i=1,steps do
        local x,z=fromX+dx*i/steps,fromZ+dz*i/steps
        local ground=terrain(x,z)
        local y,surface=Camera.sample(x,z,last.y,last.surface)
        if surface and ground>y+.02 then
            y,surface=nil,nil
        end
        if not surface then
            if last.surface and math.abs(ground-last.y)>maxStep then
                last.blocked=true
                return last
            end
            y=ground
        end
        last={x=x,z=z,y=y,surface=surface,touched=last.touched or surface~=nil}
    end
    return last
end

-- The stock physics sweep sees the enclosure shell as a solid building,
-- wall or fence. Use the game's spatial foundation flags to identify an
-- enclosure near the constrained movement. The alternate sweep keeps
-- collisions with people, dinosaurs, vehicles, props and gates.
local function enclosureSweepFlags(physics,spatial,flags)
    if not physics or not spatial or type(flags)~='number' or
        type(spatial.SphereQuery)~='function' then return end
    local foundation,ignored=0,0
    for _,name in ipairs({'Flag_Foundation_Aviary','Flag_Foundation_Lagoon'}) do
        if type(spatial[name])=='number' then foundation=foundation|spatial[name] end
    end
    if foundation==0 then return end
    for _,name in ipairs({'Flag_Building','Flag_Fence','Flag_Wall','Flag_CameraObstacle'}) do
        if type(physics[name])=='number' then ignored=ignored|physics[name] end
    end
    local reduced=flags&(~ignored)
    if reduced==flags then return end
    return reduced,foundation
end

local function nearEnclosure(spatial,vector,origin,request,hit,radius,foundation,terrain)
    local x,z=hit:GetX(),hit:GetZ()
    -- The sweep's camera radius stops it short of the shell. Check the
    -- obstructed point and the actual deck and terrain immediately ahead.
    local reach=math.max(0,tonumber(radius) or 0)+1
    local function contains(px,py,pz)
        local ok,entities=pcall(spatial.SphereQuery,vector:new(px,py,pz),reach,foundation)
        return ok and type(entities)=='table' and #entities>0
    end
    return contains(x,hit:GetY(),z) or contains(x,origin.y,z) or
        contains(request.x,request.y,request.z) or
        contains(x,terrain(x,z),z)
end

-- Lagoon walls can stop the camera before its sphere reaches the lagoon
-- foundation, particularly on submerged decks. The stock building editor
-- can also locate the lagoon interior with a downward ray. Sample only
-- points supported by the verified bridge, including just beyond the wall.
local function nearLagoon(spatial,physicsAPI,physicsWorld,vector,origin,request,hit,radius,terrain)
    local lagoonFlag=spatial and spatial.Flag_Foundation_Lagoon
    if type(lagoonFlag)=='number' and type(spatial.SphereQuery)=='function' and
        nearEnclosure(spatial,vector,origin,request,hit,radius,lagoonFlag,terrain) then
        return true
    end
    -- This is the lagoon-floor collision category used by the stock
    -- editor's interior raycast. A generic building or landscape hit is
    -- insufficient evidence that the camera is crossing a lagoon.
    local floor=physicsAPI and physicsAPI.Flag_LagoonFloor
    local canRay=type(floor)=='number' and type(physicsAPI.RayCast)=='function'
    local canQuery=type(lagoonFlag)=='number' and type(spatial.SphereQuery)=='function'
    if not canRay and not canQuery then return false end
    local dx,dz=request.x-origin.x,request.z-origin.z
    local length=math.sqrt(dx*dx+dz*dz)
    if length<.0001 then return false end
    dx,dz=dx/length,dz/length
    local function probe(x,z,height)
        local ground=terrain(x,z)
        if canQuery then
            -- The foundation volume can sit below the deck or the rim.
            local y=math.min(height,ground)
            local ok,hits=pcall(spatial.SphereQuery,vector:new(x,y,z),2,lagoonFlag)
            if ok and type(hits)=='table' and #hits>0 then return true end
        end
        if not canRay then return false end
        local rayStart=vector:new(x,math.max(height,ground)+32,z)
        local rayEnd=vector:new(x,math.min(height,ground)-64,z)
        local ok,hits=pcall(physicsAPI.RayCast,physicsWorld,rayStart,rayEnd,floor,1)
        return ok and type(hits)=='table' and #hits>0
    end
    local x,z=hit:GetX(),hit:GetZ()
    local y,surface=Camera.sample(x,z,origin.y,origin.surface)
    if not surface then return false end
    if probe(x,z,y) then return true end
    -- A short sweep can stop several metres before the interior. Walk the
    -- published deck geometry in both directions, stopping at its ends or
    -- any height discontinuity. The probe never moves the camera itself.
    local limit=math.min(12,math.max(8,(tonumber(radius) or 0)+8))
    for _,direction in ipairs({1,-1}) do
        local support,previous=surface,y
        for step=1,math.floor(limit*2) do
            local offset=direction*step*.5
            local px,pz=x+dx*offset,z+dz*offset
            local height,deck=Camera.sample(px,pz,previous,support)
            if not deck or math.abs(height-previous)>maxStep then break end
            support,previous=deck,height
            if step%4==0 and probe(px,pz,height) then
                cameraTrace('lagoon detected along continuous deck')
                return true
            end
        end
    end
    return false
end

function Camera.install(guest,vector)
    if type(guest)~='table' or type(guest.Advance)~='function' or
        type(guest.GetBaseHeight)~='function' or type(guest.SweepAndSlide)~='function' then
        return false
    end
    if cameraBindings[guest] then return true end
    local originalAdvance,originalHeight,originalSweep=guest.Advance,guest.GetBaseHeight,guest.SweepAndSlide
    guest.GetBaseHeight=function(data,world,pos,movement,dt,...)
        local terrainHeight,walkway=originalHeight(data,world,pos,movement,dt,...)
        local frame=frameContext
        if not frame or frame.data~=data or walkway~=nil then return terrainHeight,walkway end
        if not frame.start then
            local origin=frame.origin
            local ground=world.gameterrain:GetTerrainHeight(origin)
            local previous=data.tGuestCamData.nPrevBaseHeight
            local reference=type(previous)=='number' and previous or ground
            local y,surface=Camera.sample(origin:GetX(),origin:GetZ(),reference)
            if surface and ground>y+.02 then y,surface=nil,nil end
            frame.start={x=origin:GetX(),z=origin:GetZ(),y=y or ground,surface=surface}
        end
        local start=frame.start
        -- Stock asks separately for the origin height during its crouch
        -- collision sweep. It must retain the height from before movement.
        if movement==nil then
            if start.surface and math.abs(pos:GetX()-start.x)<.001 and math.abs(pos:GetZ()-start.z)<.001 then
                return start.y
            end
            return terrainHeight,walkway
        end
        local result=Camera.move(frame.terrain,start.x,start.z,start.y,start.surface,pos:GetX(),pos:GetZ())
        if result.touched then
            frame.request=result
            if result.surface and not start.surface then cameraTrace('entered deck elevation='..string.format('%.2f',result.y)) end
            if result.blocked then cameraTrace('unsafe edge blocked') end
            return result.y
        end
        return terrainHeight,walkway
    end
    guest.SweepAndSlide=function(physics,start,target,flags,radius,iterations,...)
        local frame=frameContext
        if not frame or not frame.request or frame.inSweep then
            return originalSweep(physics,start,target,flags,radius,iterations,...)
        end
        local request=frame.request
        local offset=target:GetY()-request.y
        local clamped=vector:new(request.x,target:GetY(),request.z)
        frame.inSweep=true
        local result=originalSweep(physics,start,clamped,flags,radius,iterations,...)
        frame.inSweep=false
        if result then
            local origin=frame.start
            local supported=Camera.move(frame.terrain,origin.x,origin.z,origin.y,origin.surface,result:GetX(),result:GetZ())
            local distance=(clamped:GetX()-start:GetX())^2+(clamped:GetZ()-start:GetZ())^2
            local shortfall=(clamped:GetX()-result:GetX())^2+(clamped:GetZ()-result:GetZ())^2
            if distance>.0001 and shortfall>distance*.25 then
                cameraTrace('native collision constrained deck movement')
                -- Only retry a supported deck step. Ground travel and a
                -- rejected edge keep the unmodified native collision mask.
                if not request.blocked and (origin.surface or request.surface) and api then
                    local reduced,foundation=enclosureSweepFlags(api.physics,api.spatial,flags)
                    local attempted={}
                    local function retry(mask,message,...)
                        if not mask or mask==flags or attempted[mask] then return end
                        attempted[mask]=true
                        frame.inSweep=true
                        local alternative=originalSweep(physics,start,clamped,mask,radius,iterations,...)
                        frame.inSweep=false
                        if not alternative then return end
                        local remaining=(clamped:GetX()-alternative:GetX())^2+(clamped:GetZ()-alternative:GetZ())^2
                        if remaining>=shortfall then return end
                        local safe=Camera.move(frame.terrain,origin.x,origin.z,origin.y,origin.surface,alternative:GetX(),alternative:GetZ())
                        if safe.touched and not safe.blocked then
                            result,supported,shortfall=alternative,safe,remaining
                            cameraTrace(message)
                        end
                    end
                    if reduced and nearEnclosure(api.spatial,vector,origin,request,result,radius,foundation,frame.terrain) then
                        retry(reduced,'enclosure wall bypass on deck',...)
                    end
                    if shortfall>distance*.25 then
                        if nearLagoon(api.spatial,api.physics,physics,vector,origin,request,result,radius,frame.terrain) then
                            cameraTrace('lagoon interior confirmed on deck')
                            retry(reduced,'lagoon wall bypass on deck',...)
                            -- A lagoon shell may also use a scenery collider.
                            -- Try removing prop collision only after identifying
                            -- the lagoon, retaining moving actors and gates.
                            local prop=api.physics and api.physics.Flag_Prop
                            if shortfall>distance*.25 and type(prop)=='number' then
                                retry((reduced or flags)&(~prop),'lagoon prop-shell bypass on deck',...)
                            end
                            if shortfall>distance*.25 then cameraTrace('lagoon collision remained constrained') end
                        else
                            cameraTrace('lagoon interior not detected near blocked deck')
                        end
                    end
                end
            end
            frame.data.tGuestCamData.nPrevBaseHeight=supported.y
            if supported.touched then
                return vector:new(supported.x,supported.y+offset,supported.z)
            end
        end
        return result
    end
    guest.Advance=function(data,world,...)
        local state=data and data.tGuestCamData
        if #surfaces==0 or not state or state.bWalkway or state.bAnimationInProgress or state.bDisableMovement or
            not data.tFinal or not data.tFinal.vCameraPos or not data.tDelta or not data.tDelta.vDisplace or
            not world or not world.gameterrain then
            return originalAdvance(data,world,...)
        end
        local origin=data.tFinal.vCameraPos+data.tDelta.vDisplace
        cameraTrace('normal first-person advance active')
        local previous=frameContext
        frameContext={data=data,origin=origin,terrain=function(x,z)
            return world.gameterrain:GetTerrainHeight(vector:new(x,origin:GetY(),z))
        end}
        local result=table.pack(pcall(originalAdvance,data,world,...))
        frameContext=previous
        if not result[1] then error(result[2],0) end
        return table.unpack(result,2,result.n)
    end
    cameraBindings[guest]=true
    cameraTrace('guest camera height and movement bound')
    return true
end

return Camera
