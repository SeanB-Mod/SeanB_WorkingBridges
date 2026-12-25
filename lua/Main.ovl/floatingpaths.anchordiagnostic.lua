-- Each explicit assignment/panel event saves the previous completed capture
-- before arming one next rebuild. No frame hook, scan or automatic retry.
local g=_G
local M={}
local requested=false
local drivingModules=setmetatable({},{__mode='k'})
local selectedHex
local taskModules=setmetatable({},{__mode='k'})
local inspectModules=setmetatable({},{__mode='k'})
local function send(value)
    local debug=g.api and g.api.debug
    if not debug or g.type(debug.AddCrashAnnotationString)~='function' then return false end
    return g.pcall(debug.AddCrashAnnotationString,'FloatingPathsAnchorDiagnostic/v1',value)
end
local function hexID(value)
    if g.type(value)~='number' or value<=0 or value~=value then return nil end
    if g.math.type and g.math.type(value)~='integer' then
        if value>9007199254740991 or g.math.floor(value)~=value then return nil end
    end
    local ok,text=g.pcall(g.string.format,'%x',value)
    if not ok or #text>16 or not text:match('^[0-9a-f]+$') then return nil end
    return text
end
function M.HookTaskMode(mode,recordsSource)
    if g.type(mode)~='table' or taskModules[mode] then return end
    taskModules[mode]=true
    if M.HybridPreflightHook then M.HybridPreflightHook(mode,g.api,recordsSource)end
    send('ui-task-hook')
    -- Stock Confirm dispatches post assignments separately from ordinary tasks.
    for _,name in g.ipairs({'_InsertTask','_AssignVehicleToPost'}) do
        local original=mode[name]
        if g.type(original)=='function' then
            mode[name]=function(self,...)
                local result=g.table.pack(original(self,...))
                if result[1]==true then
                    local id=hexID(self.vehicle)
                    if id then send('feed-arm '..id) end
                    if id and send('cycle '..id) then requested=true;selectedHex=id end
                end
                return g.table.unpack(result,1,result.n)
            end
        end
    end
end
function M.HookInspectMode(mode)
    if g.type(mode)~='table' or inspectModules[mode] or g.type(mode.Init)~='function' then return end
    inspectModules[mode]=true
    send('ui-inspect-hook')
    local original=mode.Init
    mode.Init=function(self,...)
        local result=g.table.pack(original(self,...))
        -- Only the selected vehicle panel requests a report and one next rebuild.
        if M.HybridReport then M.HybridReport(g.api)end
        if requested and hexID(self.vehicle)==selectedHex then
            send('feed-report')
            send('cycle '..selectedHex)
        end
        return g.table.unpack(result,1,result.n)
    end
end
function M.HookDrivingMode(mode)
    if g.type(mode)~='table' or drivingModules[mode] or g.type(mode.Shutdown)~='function' then return end
    drivingModules[mode]=true
    local original=mode.Shutdown
    mode.Shutdown=function(self,...)
        -- Stock uses nVehicleEntityID and may clear it during base shutdown.
        local id=hexID(self.nVehicleEntityID)
        local result=g.table.pack(original(self,...))
        if id then
            if send('cycle '..id) then requested=true;selectedHex=id end
            send('resync '..id)
        end
        return g.table.unpack(result,1,result.n)
    end
end

-- FP215 bounded native/physics bridge handoff.
local HybridSupport=(function()
-- Separate deck-layer validation. Does not alter collision, terrain or routing.
-- Adapters use stock api.physics on the game Lua thread. Each Step performs at
-- most budget queries; missing physics/collision is an unapproved bridge.
local M = {}
local finite = function(x) return type(x)=='number' and x==x and math.abs(x)<100000 end
function M.Begin(bridge, identity, radius, margin, lateral, profile)
  lateral=lateral or 0
  if type(bridge)~='table' or type(identity)~='string' or #identity>256 or not finite(radius) or radius<=0 or not finite(margin) or margin<0 then return nil end
  for _,key in ipairs({'ax','ay','az','bx','by','bz','half_width'}) do if not finite(bridge[key]) then return nil end end
  if not finite(lateral) or bridge.half_width<math.abs(lateral)+radius+margin then return nil end
  local dx,dy,dz=bridge.bx-bridge.ax,bridge.by-bridge.ay,bridge.bz-bridge.az
  local horizontal=math.sqrt(dx*dx+dz*dz)
  if horizontal<0.5 or horizontal>2048 then return nil end
  if profile and (type(profile)~='table' or not finite(profile.start) or not finite(profile.length) or profile.start<0 or profile.length<horizontal or profile.start+horizontal>profile.length+.001) then return nil end
  -- Conservative center corridor; support for both sides of the Ranger.
  local steps=math.ceil(math.sqrt(dx*dx+dy*dy+dz*dz)/2)
  return {identity=identity, bridge=bridge, radius=radius, lateral=lateral, profile=profile, horizontal=horizontal, steps=steps, sample=0, phase=0, state='pending', nx=-dz/horizontal,nz=dx/horizontal,queries=0}
end
local function offset(job,t)
  local p=job.profile
  if not p then return job.lateral end
  local d=p.start+job.horizontal*t
  local u=math.max(0,math.min(1,math.min(d,p.length-d)/8))
  return job.lateral*u*u*(3-2*u)
end
function M.Step(job, identity, physics, budget)
  if not job or job.state~='pending' then return job and job.state or 'invalid' end
  if identity~=job.identity then job.state='stale';return job.state end
  if type(physics)~='table' or type(physics.support)~='function' or type(physics.clearance)~='function' then job.state='unavailable';return job.state end
  budget=math.max(0,math.min(8,math.floor(tonumber(budget) or 0)))
  local b=job.bridge
  for _=1,budget do
    local t=job.sample/job.steps
    local lateral=offset(job,t)
    local x,y,z=b.ax+(b.bx-b.ax)*t+lateral*job.nx,b.ay+(b.by-b.ay)*t,b.az+(b.bz-b.az)*t+lateral*job.nz
    local called,ok
    if job.phase<3 then
      local side=job.phase-1
      called,ok=pcall(physics.support,x+side*job.radius*job.nx,y,z+side*job.radius*job.nz)
    else
      -- Sweep only between adjacent samples at deck height, never from ground
      -- below or towards another XZ-overlapping bridge.
      local u=math.min(job.sample+1,job.steps)/job.steps
      called,ok=pcall(physics.clearance,x,y,z,b.ax+(b.bx-b.ax)*u+offset(job,u)*job.nx,b.ay+(b.by-b.ay)*u,b.az+(b.bz-b.az)*u+offset(job,u)*job.nz,job.radius)
    end
    job.queries=job.queries+1
    if not called or ok~=true then
      job.failure=(called and physics.failure) or {x=x,y=y,z=z,hits=-1,distance=-1,normal=-2}
      job.failure.phase=job.phase;job.failure.sample=job.sample;job.failure.stage=not called and 5 or (job.phase<3 and 3 or 4)
      job.state=called and 'blocked' or 'unavailable';return job.state
    end
    job.phase=job.phase+1
    if job.phase==4 then
      job.phase=0;job.sample=job.sample+1
      if job.sample>job.steps then job.state='approved';return job.state end
    end
  end
  return job.state
end
return M

end)()
local HybridPhysics=(function()
-- Stock Helpers.RaycastUtils establishes these call shapes and hit fields.
-- No PhysicsDisabledProp flag: collision-disabled scenery is not an obstacle.
local M={}
function M.Create(api,Vector3)
  if not api or not api.physics or not api.entity or not Vector3 then return nil end
  local p=api.physics
  local flags=0
  for _,name in ipairs({'Landscape','Prop','Gate','Building','Wall','Fence','Track','Pylon','Foliage','LagoonFloor'}) do
    if type(p['Flag_'..name])~='number' then return nil end
    flags=flags|p['Flag_'..name]
  end
  local world=api.entity.FindEntityByName('MainPhysicsWorld')
  if not world or type(p.RayCast)~='function' or type(p.SphereSweep)~='function' then return nil end
  local function vec(x,y,z)return Vector3:new(x,y,z)end
  local result={}
  local function failed(hits,x,y,z,query)
    local h=type(hits)=='table' and hits[1];local ny=-2
    if h and h.vNormal then local ok,n=pcall(function()return h.vNormal:GetY()end);if ok and type(n)=='number' then ny=n end end
    result.failure={x=x,y=y,z=z,hits=type(hits)=='table' and #hits or -1,distance=h and h.nDistance or -1,normal=ny,query=query,entity=h and h.nEntityID or 0,worldhit=h and h.nEntityID==world and 1 or 0,detail=0,terrainhits=-1,terraindistance=-1}
    if h then
      local function components(v)return v:GetX(),v:GetY(),v:GetZ()end
      if h.vPosition then local ok,hx,hy,hz=pcall(components,h.vPosition);if ok then result.failure.hx,result.failure.hy,result.failure.hz=hx,hy,hz;result.failure.detail=result.failure.detail|1 end end
      if h.vNormal then local ok,nx,_,nz=pcall(components,h.vNormal);if ok then result.failure.nx,result.failure.nz=nx,nz;result.failure.detail=result.failure.detail|2 end end
    end
    return false
  end
  result.support=function(x,y,z)
      local hits=p.RayCast(world,vec(x,y+.6,z),vec(x,y-.6,z),flags,1)
      if type(hits)~='table' or #hits~=1 then return failed(hits,x,y,z,{kind=1,a={x,y+.6,z},b={x,y-.6,z}}) end
      local h=hits[1]
      -- Short vertical interval excludes an underlying path or other deck.
      local good=type(h.nDistance)=='number' and math.abs(h.nDistance-.6)<=.18
        and h.vNormal and h.vNormal:GetY()>=.7 or false
      if not good then return failed(hits,x,y,z,{kind=1,a={x,y+.6,z},b={x,y-.6,z}})end;result.failure=nil;return true
    end
    result.clearance=function(x,y,z,xx,yy,zz,radius)
      -- Sphere bottom clears the deck by 20cm. A forward pair covers each
      -- segment; support checks separately establish the deck under the wheels.
      local hits=p.SphereSweep(world,vec(x,y+radius+.2,z),vec(xx,yy+radius+.2,zz),radius,flags,1)
      if type(hits)~='table' or #hits~=0 then return failed(hits,x,y,z,{kind=2,a={x,y+radius+.2,z},b={xx,yy+radius+.2,zz},radius=radius})end;result.failure=nil;return true
    end
  -- One optional replay against landscape only identifies terrain intrusion.
  -- The UI charges this query against the same four-query frame budget.
  result.inspect=function(f)
    if type(f)~='table' or type(f.query)~='table' or f.hits<1 then return end
    local q=f.query;local a,b=vec(table.unpack(q.a)),vec(table.unpack(q.b));local hits
    if q.kind==1 then hits=p.RayCast(world,a,b,p.Flag_Landscape,1)
    elseif q.kind==2 then hits=p.SphereSweep(world,a,b,q.radius,p.Flag_Landscape,1) else return end
    if type(hits)=='table' then f.terrainhits=#hits;f.terraindistance=hits[1] and hits[1].nDistance or -1;f.detail=(f.detail or 0)|4 end
  end
  return result
end
return M

end)()
local HybridUI=(function()
-- Embedded into the existing AnchorDiagnostic module by prepare_lua.py.
-- Bounded physics jobs run on the normal game Lua/UI thread; no worker calls
-- Lua or physics APIs. Idle work is one boolean native poll every eight ticks.
local M={}
local Support,Physics
local probe,attempted,job,serial,frame=nil,false,nil,0,0
function M.Configure(s,p)Support,Physics=s,p end
local function send(api,text)
 return api and api.debug and type(api.debug.AddCrashAnnotationString)=='function'
  and pcall(api.debug.AddCrashAnnotationString,'FloatingPathsHybridDeck/v1',text)
end
local function signature(records)
 local rows={};for _,r in ipairs(records)do rows[#rows+1]=tostring(r.entity)..':'..tostring(r.line)end
 return table.concat(rows,';')
end
local function snapshot(records,api)
 if type(records)~='table' or #records==0 or #records>512 then return nil end
 local civil
 if api.world and type(api.world.GetWorldAPIs)=='function' then local ok,world=pcall(api.world.GetWorldAPIs);if ok and world then civil=world.civileng end end
 local rows,degree={},{}
 for _,record in ipairs(records)do
  local c=civil or record.civileng
  if not c or type(c.GetConnectionJunctions)~='function' or c:IsConnection(record.entity)~=true then return nil end
  local values={};for v in record.line:gmatch('[^%s]+')do if v~='S' then values[#values+1]=tonumber(v) end end
  if #values~=7 then return nil end
  local a,b=c:GetConnectionJunctions(record.entity)
  local p=api.transform.CalculateWorldTransform(a):GetPos();local q=api.transform.CalculateWorldTransform(b):GetPos()
  local function close(v,x,y,z)return math.abs(v:GetX()-x)<=.02 and math.abs(v:GetY()-y)<=.02 and math.abs(v:GetZ()-z)<=.02 end
  if close(q,values[1],values[2],values[3]) and close(p,values[4],values[5],values[6]) then a,b,p,q=b,a,q,p end
  if not close(p,values[1],values[2],values[3]) or not close(q,values[4],values[5],values[6]) then return nil end
  a,b=tostring(a),tostring(b);degree[a]=(degree[a] or 0)+1;degree[b]=(degree[b] or 0)+1
  rows[#rows+1]={a=a,b=b,raw=values,phase=0,state='pending',pass=0,laneState=0,lanes=values[7]>=3.6 and (values[4]-values[1])^2+(values[6]-values[3])^2>=48^2}
 end
 for _,r in ipairs(rows)do r.ea=degree[r.a]==1 and 1 or 0;r.eb=degree[r.b]==1 and 1 or 0 end
 return rows
end
local lastUiCode
local function uiCode(api,code)if code~=lastUiCode then lastUiCode=code;send(api,'H1 UI '..code)end end
local function begin(records,api)
 local ok,rows=pcall(snapshot,records,api);if not ok then uiCode(api,1);return nil end;if not rows then uiCode(api,2);return nil end
 local okV,Vector3=pcall(require,'Vector3');if not okV then uiCode(api,3);return nil end
 local physics=Physics.Create(api,Vector3);if not physics then uiCode(api,4);return nil end
 local world=api.entity.FindEntityByName('MainPhysicsWorld')
 serial=serial+1;if not send(api,'H1 BEGIN '..serial)then uiCode(api,5);return nil end;uiCode(api,0)
 return {serial=serial,rows=rows,index=1,signature=signature(records),workerIdentity='deck-job:'..tostring(serial),physics=physics,world=world,Vector3=Vector3}
end
local function bankFailure(r,side,x,y,z,hits)
 local h=type(hits)=='table' and hits[1];local ny=-2
 if h and h.vNormal then local ok,n=pcall(function()return h.vNormal:GetY()end);if ok then ny=n end end
 r.failure={stage=side,part=0,sample=0,phase=0,x=x,y=y,z=z,hits=type(hits)=='table' and #hits or -1,distance=h and h.nDistance or -1,normal=ny};return false
end
local function bank(j,r,side,api)
 local v=r.raw;local dx,dz=v[4]-v[1],v[6]-v[3];local length=math.sqrt(dx*dx+dz*dz);if length<.5 then return false end
 local endpoint=side==1 and 1 or 4;local extend=side==1 and r.ea or r.eb;local sign=side==1 and -1 or 1
 local x,y,z=v[endpoint],v[endpoint+1],v[endpoint+2];x,z=x+sign*extend*2.5*dx/length,z+sign*extend*2.5*dz/length
 if extend==1 then
  local V=j.Vector3;local hits=api.physics.RayCast(j.world,V:new(x,y+4,z),V:new(x,y-4,z),api.physics.Flag_Landscape,1)
  if type(hits)~='table' or #hits~=1 or type(hits[1].nDistance)~='number' then return bankFailure(r,side,x,y,z,hits)end
  local h=y+4-hits[1].nDistance
  if h~=h or math.abs(h-y)>2.5*.7+.15 or not hits[1].vNormal or hits[1].vNormal:GetY()<.7 then return bankFailure(r,side,x,y,z,hits)end
  y=h
 end
 r[side==1 and 'first' or 'last']={x,y,z};return true
end
local function geometry(a,b,width)return {ax=a[1],ay=a[2],az=a[3],bx=b[1],by=b[2],bz=b[3],half_width=width}end
local function emit(j,r,api)
 local v=r.raw;local ay=r.first and r.first[2] or v[2];local by=r.last and r.last[2] or v[5]
 if r.state~='approved' or r.laneState==1 then
  local f=r.failure or {stage=5};local function n(v,default)return type(v)=='number' and v==v and math.abs(v)<100000 and v or default end
  send(api,string.format('H2 F %d %d %d %d %d %d %.6f %.6f %.6f %d %.6f %.6f',j.serial,j.index,n(f.stage,5),n(f.part,r.part or 0),n(f.sample,0),n(f.phase,0),n(f.x,v[1]),n(f.y,v[2]),n(f.z,v[3]),n(f.hits,-1),n(f.distance,-1),n(f.normal,-2)))
  local eid=type(f.entity)=='number' and f.entity>=0 and f.entity<=9007199254740991 and math.floor(f.entity) or 0
  send(api,string.format('H3 C %d %d %d %d %d %.6f %.6f %.6f %.6f %.6f %d %.6f',j.serial,j.index,n(f.detail,0),eid,n(f.worldhit,0),n(f.hx,0),n(f.hy,0),n(f.hz,0),n(f.nx,0),n(f.nz,0),n(f.terrainhits,-1),n(f.terraindistance,-1)))
 end
 send(api,string.format('H4 L %d %d %d %.6f',j.serial,j.index,r.laneState or 0,r.laneState==2 and 1.8 or 0))
 if r.laneState==2 then send(api,string.format('H6 P %d %d 1',j.serial,j.index))end
 send(api,string.format('H1 D %d %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %d %d %d',j.serial,v[1],v[2],v[3],v[4],v[5],v[6],v[7],ay,by,r.ea,r.eb,r.state=='approved' and 2 or 1))
end
function M.Tick(records,api)
 if not Support or not Physics then return end
 frame=frame+1
 if not attempted then
  attempted=true
  if package and type(package.loadlib)=='function' then local ok,fn=pcall(package.loadlib,'Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll','FP_HybridNeedsDeckProof');if ok and type(fn)=='function'then probe=fn end end
 end
 if not probe then return end
 if not job then
  if frame%8~=0 then return end
  local ok,needed=pcall(probe,false,true);if not ok or needed~=true then return end
  job=begin(records,api);if not job then return end
 end
 if signature(records)~=job.signature then job=nil;return end
 -- Keep the normal budget for small parks. Larger sets can use the
 -- existing eight-query worker ceiling while a route is waiting.
 local budget=#job.rows>32 and 8 or 4
 while budget>0 and job do
  local r=job.rows[job.index]
  if not r then send(api,'H1 END '..job.serial..' '..#job.rows);job=nil;return end
  if r.phase<2 then
   local side=r.phase+1;local ok,result=pcall(bank,job,r,side,api);budget=budget-1
   if not ok or result~=true then r.state='blocked';r.phase=5 else r.phase=r.phase+1 end
  elseif r.phase==2 then
   local v=r.raw;r.parts={r.first,{v[1],v[2],v[3]},{v[4],v[5],v[6]},r.last};r.part=1;r.phase=3
  elseif r.phase==3 then
   local a,b=r.parts[r.part],r.parts[r.part+1]
   if not b then
    if r.lanes and r.pass<2 then r.pass=r.pass+1;r.part=1;r.worker=nil else r.laneState=r.lanes and 2 or 0;r.state='approved';r.phase=5 end
   elseif (a[1]-b[1])^2+(a[3]-b[3])^2<.0001 then r.part=r.part+1
   else
    if not r.worker then
     r.worker=Support.Begin(geometry(a,b,r.raw[7]),job.workerIdentity,1.2,.35,r.pass==1 and 1.8 or r.pass==2 and -1.8 or 0)
    end
    if not r.worker then if r.pass>0 then r.laneState=1;r.state='approved' else r.state='blocked' end;r.phase=5
    else
     local before=r.worker.queries;local state=Support.Step(r.worker,job.workerIdentity,job.physics,budget);budget=budget-(r.worker.queries-before)
     if state=='approved' then r.part=r.part+1;r.worker=nil elseif state~='pending' then r.failure=r.worker.failure;if r.failure then r.failure.part=r.part end;if r.pass>0 then r.laneState=1;r.state='approved';r.phase=5 else r.state='blocked';r.phase=4 end end
    end
   end
  elseif r.phase==4 then
   if r.failure and r.failure.query and (r.failure.hits or 0)>0 and type(job.physics.inspect)=='function' then
    budget=budget-1;pcall(job.physics.inspect,r.failure)
   end
   r.phase=5
  else emit(job,r,api);job.index=job.index+1 end
 end
end
function M.Reset()job=nil;frame=0 end
function M.Report(api)send(api,'H1 REPORT')end
return M

end)()
local HybridPreflight=(function()
-- Preserve the original ground verdict; only a complete bridge proof may
-- extend a negative selection-screen verdict. One active selection at a time.
local M={};local serial=0;local job;local pending,approved;local attempted=false
local taskQueue={}
local taskStats={0,0,0,0,0,0,0,0,0,0}
local function send(api,text)return api and api.debug and type(api.debug.AddCrashAnnotationString)=='function' and pcall(api.debug.AddCrashAnnotationString,'FloatingPathsHybridDeck/v1',text)end
function M.Reset(api)
 -- Abandon old world references without calling into a destroyed task manager.
 if job and not job.done then send(api,'P1 CANCEL')end
 job=nil;taskQueue={}
end
local function exports()
 if attempted then return pending and approved end;attempted=true
 if not package or type(package.loadlib)~='function' then return false end
 local dll='Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll'
 local ok,a=pcall(package.loadlib,dll,'FP_HybridPreflightPending');local yes,b=pcall(package.loadlib,dll,'FP_HybridPreflightApproved')
 if ok and yes and type(a)=='function' and type(b)=='function' then pending,approved=a,b end
 return pending and approved
end
local function poll(fn)local ok,value=pcall(fn,false,true);return ok and value==true end
function M.Report(api)
 local values={table.unpack(taskStats)};values[11]=#taskQueue;values[12]=(job and job.kind=='task' and not job.done)and 1 or 0
 send(api,string.format('P2 TASK %d %d %d %d %d %d %d %d %d %d %d %d',table.unpack(values)))
end
function M.Tick(api)
 local j=job;if not j or not j.callback then return end
 if j.done then return end
 j.ticks=j.ticks+1
 if poll(approved) then j.done=true;send(api,'H1 REPORT');send(api,'P1 CANCEL');j.callback(true)
 elseif not poll(pending) then j.done=true;send(api,'H1 REPORT');send(api,'P1 CANCEL');j.callback(false) end
end
function M.IsSelecting()return job~=nil and job.kind~='task' and not job.done end
function M.HasTaskWork()return (job and job.kind=='task' and not job.done) or #taskQueue>0 end
local function taskAlive(j)return not j.cancelled and (j.isAlive and j.isAlive()or not j.isAlive and j.owner.bHasState==true and j.owner.entityID==j.uid)end
local function discard(j)j.cancelled=true;if j.discard then j.discard()end end
local function cancelTask(owner,api)
 taskStats[8]=taskStats[8]+1
 for i=#taskQueue,1,-1 do if taskQueue[i].owner==owner then discard(taskQueue[i]);table.remove(taskQueue,i)end end
 if job and job.kind=='task' and job.owner==owner then discard(job);job.done=true;job=nil;send(api,'P1 CANCEL')end
end
-- A queued task repeats reachability before AINavigateToTarget. Preserve its
-- original callback exactly once; a negative ground reply waits for a complete
-- bridge proof rather than passing false immediately or inventing permission.
function M.TaskTick(owner,api)
 taskStats[10]=taskStats[10]+1
 if M.IsSelecting() then return false end
 if job and job.kind=='task' and not taskAlive(job)then discard(job);job.done=true;job=nil;send(api,'P1 CANCEL')end
 while (not job or job.done) and #taskQueue>0 do
  local j=taskQueue[1];if not taskAlive(j)then taskStats[9]=taskStats[9]+1;discard(j);table.remove(taskQueue,1)
  elseif j.owner~=owner then return false
  else
   table.remove(taskQueue,1);serial=serial+1;j.serial=serial;j.ticks=0;j.done=false;job=j;local runSerial=serial
   taskStats[4]=taskStats[4]+1
   local function finish(value,...)
    if job~=j or j.serial~=runSerial or j.done or not taskAlive(j)then return end
    taskStats[value and 6 or 7]=taskStats[value and 6 or 7]+1
    j.done=true;send(api,'H1 REPORT');send(api,'P1 CANCEL');return j.originalCallback(value,...)
   end
   j.callback=function(value)if taskAlive(j)then taskStats[value and 6 or 7]=taskStats[value and 6 or 7]+1;return j.originalCallback(value)end end
   local opened=send(api,string.format('P1 OPEN %d %x',serial,j.uid))
   if not opened then finish(false);return false end
   local result=table.pack(pcall(j.invoke,function(reachable,...)
    if job~=j or j.serial~=runSerial or j.done or not taskAlive(j)then return end
    taskStats[5]=taskStats[5]+1
    if reachable then return finish(true,...)end
    if not poll(pending) and not poll(approved)then return finish(false,...)end
    j.groundNegative=true
   end))
   send(api,'P1 CLOSE')
   if not result[1]then finish(false);return false end
   break
  end
 end
 local j=job;if not j or j.kind~='task' or j.owner~=owner or j.done then return false end
 -- Do not consume a proof until the original asynchronous ground reply arrived.
 if j.groundNegative then M.Tick(api)end
 return job==j and not j.done
end
-- Patrol assignment checks precede creation of any visit task. These jobs have
-- component/assignment lifetime, not BaseVisitFoundation.bHasState lifetime.
-- Their sole physics driver is the existing HUD tick, not every vehicle update.
function M.PatrolTick(api)
 if M.IsSelecting()then return false end
 local j=(job and not job.done)and job or taskQueue[1]
 if not j then return false end
 -- A restored visit may stop advancing while waiting for its callback.
 -- Give the owner first chance. The HUD already services the same serialized
 -- queue and can resume a stalled head without submitting a second query.
 if not j.patrol then
  j.hudWait=(j.hudWait or 0)+1
  if j.hudWait<8 and taskAlive(j)then return false end
 end
 return M.TaskTick(j.owner,api)
end
-- Read the current park on each visit. Loading a park and deleting the
-- last span can both replace the table after the component was hooked.
local function hasBridges(recordsSource)
 local records=recordsSource and recordsSource()
 return type(records)=='table' and #records>0
end
function M.HookPatrol(base,api,recordsSource)
 if type(base)~='table' or rawget(base,'_fpHybridPatrol') or type(base._VisitPost)~='function'then return end
 base._fpHybridPatrol=true;taskStats[1]=taskStats[1]+1
 local original=base._VisitPost
 base._VisitPost=function(self,uid,target,...)
  -- With no bridge, keep the native callback and scheduling untouched.
  if not hasBridges(recordsSource)then return original(self,uid,target,...)end
  taskStats[2]=taskStats[2]+1
  local flow=self.flowMotionAPI;local component=self.tComponents and self.tComponents[uid]
  if not exports()or not component or type(flow)~='table' and type(flow)~='userdata' or type(flow.CanGetToAnyNavDestinationForFoundation)~='function'then return original(self,uid,target,...)end
  local proxy=setmetatable({}, {__index=flow})
  proxy.CanGetToAnyNavDestinationForFoundation=function(_,actor,post,owner,callback,...)
   if actor~=uid or post~=target or #taskQueue>=64 then return flow.CanGetToAnyNavDestinationForFoundation(flow,actor,post,owner,callback,...)end
   local args=table.pack(...);local j={kind='task',patrol=true,owner=self,uid=uid,target=target,originalCallback=callback}
   j.isAlive=function()
    if not self.tComponents or self.tComponents[uid]~=component or component.nCurrentAssignmentEntityID~=target then return false end
    if type(self.ShouldPatrol)=='function' and not self:ShouldPatrol(uid)then return false end
    for _,assigned in ipairs(component.tAssignedPosts or {})do if assigned==target then return true end end
    return false
   end
   j.discard=function()
    if self.tComponents and self.tComponents[uid]==component and component.tWaitingOnCallbacks then component.tWaitingOnCallbacks[target]=nil end
   end
   j.invoke=function(cb)return flow.CanGetToAnyNavDestinationForFoundation(flow,actor,post,owner,cb,table.unpack(args,1,args.n))end
   taskQueue[#taskQueue+1]=j;taskStats[3]=taskStats[3]+1
  end
  self.flowMotionAPI=proxy;local result=table.pack(pcall(original,self,uid,target,...));self.flowMotionAPI=flow
  if not result[1]then cancelTask(self,api);error(result[2])end
  return table.unpack(result,2,result.n)
 end
 local shutdown=base.Shutdown
 if type(shutdown)=='function'then base.Shutdown=function(self,...)cancelTask(self,api);return shutdown(self,...)end end
end
function M.HookFoundation(base,api,advance,recordsSource)
 if type(base)~='table' or base._fpHybridFoundation then return end
 base._fpHybridFoundation=true
 taskStats[1]=taskStats[1]+1
 for _,name in ipairs({'_CheckTargetComplexStructureIsAccessible','_FindAccessibleComplexStructure'})do
  local original=base[name]
  if type(original)=='function'then base[name]=function(self,...)
   taskStats[2]=taskStats[2]+1
   if not hasBridges(recordsSource)then return original(self,...)end
   local world=self.tWorldAPIs;local flow=world and world.flowmotion
   if not exports() or not flow or type(flow.CanGetToAnyNavDestinationForFoundation)~='function' or type(self.entityID)~='number' or self.entityID<=0 then return original(self,...)end
   local proxy=setmetatable({}, {__index=flow})
   proxy.CanGetToAnyNavDestinationForFoundation=function(_,actor,target,owner,callback,...)
    if #taskQueue>=64 then return flow.CanGetToAnyNavDestinationForFoundation(flow,actor,target,owner,callback,...)end
    local args=table.pack(...);local j={kind='task',owner=self,uid=actor,target=target,originalCallback=callback}
    j.invoke=function(cb)return flow.CanGetToAnyNavDestinationForFoundation(flow,actor,target,owner,cb,table.unpack(args,1,args.n))end
    taskQueue[#taskQueue+1]=j
    taskStats[3]=taskStats[3]+1
   end
   self.tWorldAPIs=setmetatable({flowmotion=proxy},{__index=world})
   local result=table.pack(pcall(original,self,...));self.tWorldAPIs=world
   if not result[1]then cancelTask(self,api);error(result[2])end
   return table.unpack(result,2,result.n)
  end end
 end
 local original=base.Advance
 if type(original)=='function'then base.Advance=function(self,...)
  local head=(job and not job.done)and job or taskQueue[1]
  if head and head.owner==self then head.hudWait=0 end
  if M.TaskTick(self,api) and advance then advance()end
  return original(self,...)
 end end
 for _,name in ipairs({'_Stop','_Shutdown','_ClearState'})do
  local original=base[name];if type(original)=='function'then base[name]=function(self,...)cancelTask(self,api);return original(self,...)end end
 end
end
function M.Hook(mode,api,advance)
 if type(mode)~='table' or mode._fpHybridPreflight or type(mode._CanReachDestination)~='function' then return end
 mode._fpHybridPreflight=true;local original=mode._CanReachDestination
 local tooltip=mode._GetTooltip
 if type(tooltip)=='function'then mode._GetTooltip=function(self,target,...)
  local result=table.pack(tooltip(self,target,...));local value=result[1];local j=job
  if j and j.kind~='task' and j.owner==self and j.target==target and j.uid==self.vehicle and not j.done and type(value)=='table' and
   (value.sSubLabel=='[HUD_Tooltip_CannotReachTarget]'or value.sSubLabel=='[HUD_Tooltip_CannotReachCoreStructure]')then
   local pendingTooltip={};for k,v in pairs(value)do pendingTooltip[k]=v end
   pendingTooltip.sSubLabel='[STRING_LITERAL:Value=|Checking bridge route...|]';pendingTooltip.sSubState='default';pendingTooltip.sSubIcon=nil
   if pendingTooltip.sIcon=='icons.tasks.blocked'then pendingTooltip.sIcon='icons.parkResponseTeam.taskMoveTo'end
   result[1]=pendingTooltip
  end
  return table.unpack(result,1,result.n)
 end end
 -- Raycast is part of the active selection loop; tooltip generation may be
 -- skipped while a callback is pending. Keep both its return values intact.
 local raycast=mode._Raycast
 if type(raycast)=='function' then mode._Raycast=function(self,...)
  if job and job.owner==self and not job.done then
   if advance then advance()else M.Tick(api)end
  end
  return raycast(self,...)
 end end
 local shutdown=mode.Shutdown
 if type(shutdown)=='function' then mode.Shutdown=function(self,...)
  if job and job.owner==self then job.done=true;job=nil;send(api,'P1 CANCEL')end
  return shutdown(self,...)
 end end
 mode._CanReachDestination=function(self,target,...)
  -- Revalidation of the same selected actor/target must not cancel its work.
  -- A different target, actor or closed mode still invalidates the selection.
  if job and job.owner==self and job.target==target and job.uid==self.vehicle then return end
  if job then
   if job.kind=='task' and not job.done and taskAlive(job)then job.callback=nil;job.groundNegative=nil;table.insert(taskQueue,1,job)end
   job.done=true;job=nil;send(api,'P1 CANCEL')
  end
  if not target or not exports() or type(self.vehicle)~='number' or self.vehicle<=0 then return original(self,target,...)end
  serial=serial+1;local j={serial=serial,owner=self,target=target,uid=self.vehicle,ticks=0};job=j
  local flow=self.FlowMotionAPI;if not flow then job=nil;return original(self,target,...)end
  local function wrap(fn)
   return function(_,actor,destination,owner,callback,...)
    return fn(flow,actor,destination,owner,function(reachable,...)
     if job~=j or j.done then return end
     if reachable then j.done=true;send(api,'P1 CANCEL');return callback(reachable,...)end
     if poll(pending) or poll(approved) then
      j.callback=callback
      -- Complete the stock check promptly so its normal indicator is visible.
      -- A later proven bridge result may update this same simple UI callback.
      return callback(false,...)
     else j.done=true;send(api,'H1 REPORT');return callback(false,...)end
    end,...)
   end
  end
  local proxy=setmetatable({}, {__index=function(_,key)return flow[key]end})
  proxy.CanGetTo=wrap(flow.CanGetTo);proxy.CanGetToAnyNavDestinationForFoundation=wrap(flow.CanGetToAnyNavDestinationForFoundation)
  if not send(api,string.format('P1 OPEN %d %x',serial,self.vehicle))then job=nil;return original(self,target,...)end
  self.FlowMotionAPI=proxy;local result=table.pack(pcall(original,self,target,...));self.FlowMotionAPI=flow;send(api,'P1 CLOSE')
  if not result[1]then j.done=true;job=nil;send(api,'P1 CANCEL');error(result[2])end
  return table.unpack(result,2,result.n)
 end
end
-- Task-lifetime metadata only: no driving/target/permission changes.
function M.HookTaskReport(base,api,kind)
 if type(base)~='table' or rawget(base,'_fpHybridTaskReport') or type(base._Start)~='function' or kind<1 or kind>3 then return end
 base._fpHybridTaskReport=true
 local function report(self,active,params)
  local uid=self.entityID;params=params or self.tParams or {};local target=params.nDinoEntity or params.targetEntityID or params.nTargetEntityID or 0
  if type(uid)=='number' and uid>0 and uid<=9007199254740991 and uid==math.floor(uid) and type(target)=='number' and target>=0 and target<=9007199254740991 and target==math.floor(target) then
   send(api,string.format('P3 TASK %x %d %d %x',uid,kind,active,target))
  end
 end
 local start=base._Start
 base._Start=function(self,params,...)
  report(self,1,params)
  local result=table.pack(pcall(start,self,params,...))
  if not result[1]then report(self,0,params);error(result[2])end
  return table.unpack(result,2,result.n)
 end
 local stop=base._Stop
 if type(stop)=='function'then base._Stop=function(self,...)report(self,0);return stop(self,...)end end
end
return M

end)()
local HybridEditorDriver=(function()
-- Transfer the existing bounded validator to the active building UI while the
-- normal HUD coroutine driver is inactive. Never run both owners concurrently.
local M={};local owner;local run;local editorTicks,hudTicks,suppressed=0,0,0
function M.Configure(fn)run=fn end
function M.Reset()owner=nil;editorTicks,hudTicks,suppressed=0,0,0 end
function M.HUD(records,api)if owner then suppressed=suppressed+1;return end;hudTicks=hudTicks+1;if run then return run(records,api)end end
function M.Report(api)
 if api and api.debug and type(api.debug.AddCrashAnnotationString)=='function'then
  pcall(api.debug.AddCrashAnnotationString,'FloatingPathsHybridDeck/v1',string.format('P2 DRIVER %d %d %d %d',owner and 1 or 0,editorTicks,hudTicks,suppressed))
 end
end
function M.Hook(mode,api,recordsSource)
 if type(mode)~='table'or rawget(mode,'_fpHybridEditorDriver')or type(mode.Advance)~='function'or type(mode.Shutdown)~='function'then return end
 mode._fpHybridEditorDriver=true
 local init=mode.Init
 if type(init)=='function'then mode.Init=function(self,...)
  local result=table.pack(init(self,...));owner=self;return table.unpack(result,1,result.n)
 end end
 local advance=mode.Advance
 mode.Advance=function(self,...)
  owner=self;local result=table.pack(advance(self,...))
  editorTicks=editorTicks+1
  if run then pcall(function()run(recordsSource(),api)end)end
  return table.unpack(result,1,result.n)
 end
 local shutdown=mode.Shutdown
 mode.Shutdown=function(self,...)
  local result=table.pack(pcall(shutdown,self,...));if owner==self then owner=nil end
  if not result[1]then error(result[2])end
  return table.unpack(result,2,result.n)
 end
end
return M

end)()
HybridUI.Configure(HybridSupport,HybridPhysics)
local hybridRecords
local function hybridRun(records,api)
 hybridRecords=records
 if HybridPreflight.IsSelecting() then return end
 if HybridPreflight.HasTaskWork() then HybridPreflight.PatrolTick(api)
 else HybridPreflight.Tick(api) end
 return HybridUI.Tick(records,api)
end
HybridEditorDriver.Configure(hybridRun)
function M.HybridTick(records,api)return HybridEditorDriver.HUD(records,api)end
function M.HybridDriverReset(api)
 hybridRecords=nil
 HybridPreflight.Reset(api)
 HybridUI.Reset()
 return HybridEditorDriver.Reset()
end
function M.HybridBuildingHook(mode,api,recordsSource)return HybridEditorDriver.Hook(mode,api,recordsSource)end
function M.HybridSelectionTick(api,records)
 if records then hybridRecords=records end
 HybridPreflight.Tick(api)
 if hybridRecords and HybridPreflight.IsSelecting() then HybridUI.Tick(hybridRecords,api)end
end
function M.HybridReport(api)HybridEditorDriver.Report(api);HybridPreflight.Report(api);return HybridUI.Report(api)end
function M.HybridPatrolHook(base,api,recordsSource)return HybridPreflight.HookPatrol(base,api,recordsSource)end
function M.HybridTaskReportHook(base,api,kind)return HybridPreflight.HookTaskReport(base,api,kind)end
function M.HybridFoundationHook(base,api,recordsSource)return HybridPreflight.HookFoundation(base,api,nil,recordsSource)end
function M.HybridPreflightHook(mode,api,recordsSource)return HybridPreflight.Hook(mode,api,function()M.HybridSelectionTick(api,recordsSource and recordsSource())end)end
return M
