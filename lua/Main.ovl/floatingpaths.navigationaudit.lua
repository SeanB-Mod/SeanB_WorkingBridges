local M={}
local lastMessage,lastGuestTopology,junctionCheck
local last,menuSurveyDone,failedKey,retryKey,pending,tries,delay
function M.Reset()junctionCheck=nil;lastMessage=nil;lastGuestTopology=nil;last=nil;menuSurveyDone=false;failedKey=nil;retryKey=nil;pending=false;tries=0;delay=0 end
M.Reset()
function M.Invalidate()local message,q=lastMessage,junctionCheck;M.Reset();lastMessage,junctionCheck=message,q end
local function failed(key,why)
 failedKey=key
 if retryKey~=key then retryKey=key;tries=0;delay=1 end
 pending=tries<4
 return false,why
end
function M.RetryDue()
 if not pending then return false end
 delay=delay-1;if delay>0 then return false end
 tries=tries+1;delay=4^tries;if tries>=4 then pending=false end
 return true
end
local function liveAPI(records,api)
 if api.world and type(api.world.GetWorldAPIs)=='function' then
  local ok,world=pcall(api.world.GetWorldAPIs)
  if ok and world and world.civileng then return world.civileng end
 end
 return records[1] and records[1].civileng
end
-- Full native connection survey, once per published bridge layout. No movement writes.
local function survey(records,api,c)
 local lines={'NETWORK v1\n'};local queue,seen,edges,edgeKeys={}, {}, {}, {}; local cursor,count=1,0
 c=c or liveAPI(records,api)
 if not c or type(c.GetJunctionConnections)~='function' then return {'NETWORK unavailable\n'},false end
 local function enqueue(id) if not seen[id] then seen[id]=true;queue[#queue+1]=id end end
 local function point(id)
  local p=api.transform.CalculateWorldTransform(id):GetPos()
  local x,y,z=p:GetX(),p:GetY(),p:GetZ()
  if x~=x or y~=y or z~=z or math.abs(x)>100000 or math.abs(y)>100000 or math.abs(z)>100000 then error('invalid position') end
  return x,y,z
 end
 for _,r in ipairs(records)do
  -- Saved IDs may be stale during restore. Native endpoint lookup dereferences
  -- missing connections and cannot be protected by Lua pcall. Validate first.
  local valid,live=pcall(c.IsConnection,c,r.entity)
  if valid and live==true then
   local ok,a,b=pcall(c.GetConnectionJunctions,c,r.entity)
   if ok and a and b then enqueue(a);enqueue(b) end
  end
 end
 local curveLines,curveCount,curveStatus={},0,'complete'
 local widthLines,widthCount,widthStatus={},0,'complete'
 local function geometry(connection,a,b,ax,az,bx,bz)
  if type(c.GetConnectionBezierPositionXZ)~='function' then error('curve API unavailable') end
  local function sample(t)
   local p=c:GetConnectionBezierPositionXZ(connection,t)
   local x,z=p:GetX(),p:GetY() -- Native Vector2 stores X/Z in X/Y.
   if x~=x or z~=z or math.abs(x)>100000 or math.abs(z)>100000 then error('invalid curve') end
   return {x,z}
  end
  local q={};for i=0,4 do q[i+1]=sample(i/4) end
  local function d(p,x,z)return (p[1]-x)^2+(p[2]-z)^2 end
  if d(q[1],bx,bz)+d(q[5],ax,az)<d(q[1],ax,az)+d(q[5],bx,bz) then
   local rev={};for i=1,5 do rev[i]=q[6-i] end;q=rev
  end
  if d(q[1],ax,az)>.0625 or d(q[5],bx,bz)>.0625 then error('curve endpoints differ') end
  local curved=false
  local dx,dz=bx-ax,bz-az;local l2=dx*dx+dz*dz;local previous=0
  if l2<.000001 then error('degenerate XZ curve') end
  for i=2,4 do
   local ex,ez=q[i][1]-ax,q[i][2]-az;local t=(ex*dx+ez*dz)/l2;local cross=ex*dz-ez*dx
   if cross*cross/l2>.0004 or t<previous-.001 or t>1.001 then curved=true end;previous=t
  end
  local points
  if curved then
   points={};local reverse=d(sample(0),bx,bz)<d(sample(0),ax,az)
   for i=0,16 do points[#points+1]=sample(reverse and (1-i/16) or i/16) end
  else return 'L '..tostring(connection)..'\n' end
  local line={'C '..tostring(connection)..' '..#points}
  for _,p in ipairs(points)do line[#line+1]=string.format(' %.6f %.6f',p[1],p[2]) end
  return table.concat(line)..'\n'
 end
 local status='complete' 
 while cursor<=#queue do
  if #queue>2048 then status='truncated';break end
  local id=queue[cursor];cursor=cursor+1
  local ok,neighbours=pcall(c.GetJunctionConnections,c,id)
  if not ok or type(neighbours)~='table' then status='api-error';break end
  local neighboursCount=0
  for connection,other in pairs(neighbours)do
   neighboursCount=neighboursCount+1
   if neighboursCount>64 then status='truncated';break end
   if not edges[connection] then
    if count>=1024 then status='truncated';break end
    local valid,text=pcall(function()
     if c:IsConnection(connection)~=true then error('not connection') end
     local a,b=c:GetConnectionJunctions(connection)
     if not ((a==id and b==other)or(b==id and a==other))then error('endpoint mismatch')end
     local x,y,z=point(a);local u,v,w=point(b)
     local length=c:GetConnectionLength(connection)
     if type(length)~='number' or length~=length or length<=0 or length>100000 then error('invalid length')end
     enqueue(a);enqueue(b)
     local widthOK,networkElement,element,width=pcall(function()return c:GetConnectionNetworkElementWidth(connection)end)
     if widthOK and type(width)=='number' and width==width and width>=2 and width<=40 then
      widthLines[#widthLines+1]=string.format('W %s %.6f\n',tostring(connection),width);widthCount=widthCount+1
     else widthStatus='unavailable' end
     local curveOK,curve=pcall(geometry,connection,a,b,x,z,u,w)
     if curveOK then curveLines[#curveLines+1]=curve;curveCount=curveCount+1 else curveStatus='unavailable' end
     return string.format('E %s %s %s %.6f %.6f %.6f %.6f %.6f %.6f %.6f\n',tostring(connection),tostring(a),tostring(b),x,y,z,u,v,w,length)
    end)
    if not valid then status='api-error';break end
    edges[connection]=true;edgeKeys[tostring(connection)]=true;count=count+1;lines[#lines+1]=text
   end
  end
  if status~='complete' then break end
 end
 if status=='complete' then
  for _,r in ipairs(records)do if not edgeKeys[tostring(r.entity)] then status='pending-bridge-edges';break end end
 end
 lines[#lines+1]='NETWORK_END '..status..' '..count..'\n'
 lines[#lines+1]='CURVES v1\n'
 for _,line in ipairs(curveLines)do lines[#lines+1]=line end
 if status~='complete' or curveCount~=count then curveStatus='unavailable' end
 lines[#lines+1]='CURVES_END '..curveStatus..' '..curveCount..'\n'
 lines[#lines+1]='WIDTHS v1\n'
 for _,line in ipairs(widthLines)do lines[#lines+1]=line end
 if status~='complete' then widthStatus='unavailable' elseif widthCount~=count then widthStatus=widthCount>0 and 'partial' or 'unavailable' end
 lines[#lines+1]='WIDTHS_END '..widthStatus..' '..widthCount..'\n'
 return lines,status=='complete' and curveStatus=='complete'
end
local function endpointLines(records,api,ends)
 local activeCivilEng=liveAPI(records,api)
 local lines={'FP190 TOPOLOGY\n','COUNT '..tostring(#records)..' global_capacity512\n'}
 for i,r in ipairs(records)do
  local c=activeCivilEng or r.civileng
  if c and type(c.IsConnection)=='function' and type(c.GetConnectionJunctions)=='function' then
   local ok,text=pcall(function()
    if c:IsConnection(r.entity)~=true then return 'N '..i..' unverified\n' end
    local a,b=c:GetConnectionJunctions(r.entity)
    if not a or not b or a==0 or b==0 or a==b then return 'N '..i..' junctions-unavailable\n' end
    if type(c.IsJunction)=='function' and (c:IsJunction(a)~=true or c:IsJunction(b)~=true) then return 'N '..i..' junctions-pending\n' end
    local p=api.transform.CalculateWorldTransform(a):GetPos()
    local q=api.transform.CalculateWorldTransform(b):GetPos()
    local g={};for value in r.line:gmatch('[^%s]+')do if value~='S' then g[#g+1]=tonumber(value) end end
    if #g==7 then
     local function close(v,x,y,z)return math.abs(v:GetX()-x)<=.02 and math.abs(v:GetY()-y)<=.02 and math.abs(v:GetZ()-z)<=.02 end
     if close(q,g[1],g[2],g[3]) and close(p,g[4],g[5],g[6]) then a,b,p,q=b,a,q,p end
    end
    if ends then ends[i]={a,b,c,g} end
    return string.format('N %d connection=%s junctions=%s,%s nativeA=%.6f,%.6f,%.6f nativeB=%.6f,%.6f,%.6f saved=%s\n',i,tostring(r.entity),tostring(a),tostring(b),p:GetX(),p:GetY(),p:GetZ(),q:GetX(),q:GetY(),q:GetZ(),r.line)
   end)
   if not ok or not text:find('saved=S ',1,true) then return nil,('bridge endpoints pending '..tostring(r.entity)) end
   local values={};for value in r.line:gmatch('[^%s]+')do if value~='S' then values[#values+1]=tonumber(value) end end
   local ax,ay,az,bx,by,bz=text:match('nativeA=([^,]+),([^,]+),([^ ]+) nativeB=([^,]+),([^,]+),([^ ]+)')
   local native={tonumber(ax),tonumber(ay),tonumber(az),tonumber(bx),tonumber(by),tonumber(bz)}
   if #values~=7 or #native~=6 then return nil,('bridge geometry pending '..tostring(r.entity)) end
   for k=1,6 do if math.abs(values[k]-native[k])>.02 then return nil,('bridge geometry pending '..tostring(r.entity)) end end
   lines[#lines+1]=ok and text or ('N '..i..' lookup-unavailable\n')
  else return nil,('bridge API unavailable') end
 end
 return lines,activeCivilEng
end
-- Read the settled graph independently of the tool and the wider park survey.
-- Nearby endpoints are diagnostic only. Never join distinct native junctions.
function M.QueueJunctionCheck(phase,records)
 if #records==0 then junctionCheck=nil;return end
 local ids={}
 for i,r in ipairs(records) do ids[i]=tostring(r.entity)..':'..r.line end
 local key=table.concat(ids,';')
 if junctionCheck and junctionCheck.key==key and phase=='edit' then return end
 junctionCheck={phase=phase,key=key,ticks=0}
end
function M.AdvanceJunctionCheck(api,records)
 local q=junctionCheck
 if not q then return false end
 q.ticks=q.ticks+1
 if q.ticks~=12 and q.ticks~=90 and q.ticks~=270 then return true end
 local more=q.ticks<270
 if not more then junctionCheck=nil end
 local function report(msg)
  pcall(api.debug.AddCrashAnnotationString,'WorkingBridges/Corner8',
    'junction '..q.phase..' tick='..q.ticks..' spans='..#records..' '..msg)
 end
 if #records==0 or #records>512 then report('invalid count');return false end
 local ends={}
 local lines,why=endpointLines(records,api,ends)
 if not lines then report(why);return more end
 local seen,points={},{}
 local shared,missing,split=0,0,0
 local detail=''
 for i,r in ipairs(records) do
  local e=ends[i]
  for side=1,2 do
   local id,other,c,g=e[side],e[3-side],e[3],e[4]
   local k=3*(side-1)
   if seen[id] then shared=shared+1 else
    seen[id]=true
    for _,p in ipairs(points) do
     if math.abs(p[1]-g[k+1])<=.02 and math.abs(p[2]-g[k+2])<=.02 and math.abs(p[3]-g[k+3])<=.02 then
      split=split+1
      if detail=='' then detail=' splitIDs='..tostring(id)..','..tostring(p[4])..' spans='..tostring(r.entity)..','..tostring(p[5]) end
     end
    end
    points[#points+1]={g[k+1],g[k+2],g[k+3],id,r.entity}
   end
   local ok,t=pcall(c.GetJunctionConnections,c,id)
   local found=false
   if ok and type(t)=='table' then
    for connection,neighbour in pairs(t) do
     if tostring(connection)==tostring(r.entity) and tostring(neighbour)==tostring(other) then found=true;break end
    end
   end
   if not found then
    missing=missing+1
    if detail=='' then detail=' missingEdge='..tostring(r.entity)..' at='..tostring(id) end
   end
  end
 end
 local snapshot=table.concat(lines)
 local action='unchanged'
 if missing>0 or #snapshot>=1048576 then action='pending'
 elseif snapshot~=lastGuestTopology then
  -- Correct late endpoint remaps without rebuilding ranger routes or moving guests.
  local ok=pcall(api.debug.AddCrashAnnotationString,'FloatingPathsGuestTopology/v1',snapshot)
  if ok then lastGuestTopology=snapshot;action='resent' else action='failed' end
 end
 report('shared='..shared..' missing='..missing..' split='..split..' guest='..action..detail)
 return more
end
function M.Publish(records,api,force)
 if type(records)~='table' or #records>512 then return false,'global512-span capacity' end
 local signature={}
 for _,r in ipairs(records)do signature[#signature+1]=tostring(r.entity)..':'..tostring(r.line) end
 local key=table.concat(signature,';');if not force and key==last then return true end
 if not force and key==failedKey then return false,'pending native topology' end
 local lines,activeCivilEng=endpointLines(records,api)
 if not lines then return failed(key,activeCivilEng) end
 local guestTopology=table.concat(lines)
 if #guestTopology<1048576 and guestTopology~=lastGuestTopology and api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
  local ok=pcall(api.debug.AddCrashAnnotationString,'FloatingPathsGuestTopology/v1',guestTopology)
  if ok then lastGuestTopology=guestTopology end
 end
 local network,ready
 if #records==0 then network={'NETWORK v1\n','NETWORK_END complete 0\n','CURVES v1\n','CURVES_END complete 0\n'};ready=true
 else network,ready=survey(records,api,activeCivilEng) end
 if not ready then
  local snapshot=table.concat(network or {})
  local status=snapshot:match('NETWORK_END [^\n]+') or 'NETWORK_END missing'
  local curves=snapshot:match('CURVES_END [^\n]+') or 'CURVES_END missing'
  return failed(key,status..' / '..curves)
 end
 local bytes=#table.concat(lines)
 for _,line in ipairs(network)do
  if bytes+#line>=1048576 then return failed(key,'topology message capacity') end
  lines[#lines+1]=line;bytes=bytes+#line
 end
 local message=table.concat(lines);if #message>=1048576 then return failed(key,'topology message capacity') end
 if not api.debug or type(api.debug.AddCrashAnnotationString)~='function' then return failed(key,'annotation unavailable') end
 if message~=lastMessage then
  local ok,why=pcall(api.debug.AddCrashAnnotationString,'FloatingPathsNavigation/v1',message)
  if not ok then return failed(key,tostring(why)) end
  lastMessage=message
 end
 last=key;failedKey=nil;retryKey=nil;pending=false;tries=0;delay=0;return true
end
-- One post-load refresh when the user opens the path tool. Loading may finish
-- creating/moving ordinary junctions after initial bridge records are restored.
local function captureGyro(records,api)
 local c=liveAPI(records,api)
 if not c then return end
 local queue,seen,edges,registered={}, {}, {}, {}
 local lines={'GYRO ROUTES v1\n'}
 local function pos(j)
  local p=api.transform.CalculateWorldTransform(j):GetPos()
  return p:GetX(),p:GetY(),p:GetZ()
 end
 local function nearby(x,z)
  return (x-702.846)^2+(z+731.845)^2<=25^2 or (x-658.480)^2+(z+777.949)^2<=25^2
 end
 local function enqueue(j)
  if not seen[j] and #queue<96 and c:IsJunction(j)==true then
   local x,_,z=pos(j)
   if nearby(x,z) then seen[j]=true;queue[#queue+1]=j end
  end
 end
 for _,r in ipairs(records) do
  registered[r.entity]=true
  if c:IsConnection(r.entity)==true then
   local a,b=c:GetConnectionJunctions(r.entity)
   if a and b then enqueue(a);enqueue(b) end
  end
 end
 local seeds=#queue
 local count=0
 for i=1,96 do
  local j=queue[i];if not j or count>=96 then break end
  for id,other in pairs(c:GetJunctionConnections(j) or {}) do
   if count>=96 then break end
   if not edges[id] and c:IsConnection(id)==true then
    local a,b=c:GetConnectionJunctions(id)
    if ((a==j and b==other) or (b==j and a==other)) and c:IsJunction(a)==true and c:IsJunction(b)==true then
     local x,y,z=pos(a)
     local u,v,w=pos(b)
     lines[#lines+1]=string.format('LINK %s %s %s bridge=%s A=%.3f,%.3f,%.3f B=%.3f,%.3f,%.3f\n',tostring(id),tostring(a),tostring(b),tostring(registered[id]==true),x,y,z,u,v,w)

     local ok,network,element,width=pcall(c.GetConnectionNetworkElementWidth,c,id)
     if ok then
      lines[#lines+1]=string.format('ELEMENT %s network=%s element=%s width=%s\n',tostring(id),tostring(network),tostring(element),tostring(width))
     else
      lines[#lines+1]='ELEMENT '..tostring(id)..' unavailable\n'
     end

     local economy=api.world.GetWorldAPIs().economy
     if economy and type(economy.GetDistrictForConnection)=='function' then
      local ok,district=pcall(economy.GetDistrictForConnection,economy,id)
      local countOK,guests=false,nil
      if ok and district and district~=api.entity.NullEntityID and
         type(economy.GetNumGuestsInDistrict)=='function' then
       countOK,guests=pcall(economy.GetNumGuestsInDistrict,economy,district)
      end
      lines[#lines+1]=string.format('GUEST DISTRICT connection=%s district=%s guests=%s\n',
       tostring(id),ok and tostring(district) or 'query-failed',countOK and tostring(guests) or 'unknown')
     else
      lines[#lines+1]='GUEST DISTRICT unavailable\n'
     end
     edges[id]=true;count=count+1
     enqueue(other)
    end
   end
  end
 end
 lines[#lines+1]=string.format('GYRO END seeds=%d junctions=%d links=%d\n',seeds,#queue,count)
 api.debug.AddCrashAnnotationString('FloatingPathsGyroRoutes/v1',table.concat(lines))
end
local function rebuildControls(p0,p3,q,r)
 local u=q-p0*(8/27)-p3*(1/27)
 local v=r-p0*(1/27)-p3*(8/27)
 return 3*u-1.5*v,3*v-1.5*u
end
local function refreshSavedBridge(civil,record,api)
 local id=record.entity
 if civil:IsConnection(id)~=true then return false,'connection changed' end
 local _,element,width=civil:GetConnectionNetworkElementWidth(id)
 if element~=record.element or type(width)~='number' then return false,'element changed' end
 local ax,ay,az,bx,by,bz,half=record.line:match(
  '^S (%S+) (%S+) (%S+) (%S+) (%S+) (%S+) (%S+)$')
 ax,ay,az,bx,by,bz,half=tonumber(ax),tonumber(ay),tonumber(az),tonumber(bx),tonumber(by),tonumber(bz),tonumber(half)
 if not half or math.abs(width-half*2)>.02 then return false,'width changed' end
 local ja,jb=civil:GetConnectionJunctions(id)
 if not ja or not jb or civil:IsJunction(ja)~=true or civil:IsJunction(jb)~=true then
  return false,'junction unavailable'
 end
 local from,to=api.transform.CalculateWorldTransform(ja),api.transform.CalculateWorldTransform(jb)
 local function same(p,x,y,z)
  return math.abs(p:GetX()-x)<=.02 and math.abs(p:GetY()-y)<=.02 and math.abs(p:GetZ()-z)<=.02
 end
 local a,b=from:GetPos(),to:GetPos()
 if not ((same(a,ax,ay,az) and same(b,bx,by,bz)) or
         (same(b,ax,ay,az) and same(a,bx,by,bz))) then return false,'bridge moved' end
 -- Leave experimental curves to a separate geometry pass.
 local Vector2,Vector3=require('Vector2'),require('Vector3')
 local function sample(t)
  local p=civil:GetConnectionBezierPositionXZ(id,t)
  return p:GetX(),p:GetY()
 end
 local ax,az=sample(0)
 local bx,bz=sample(1)
 local function close(x,z,p) return math.abs(p:GetX()-x)<.001 and math.abs(p:GetZ()-z)<.001 end
 local forward=close(ax,az,a) and close(bx,bz,b)
 if not forward and not (close(ax,az,b) and close(bx,bz,a)) then
  return false,'curve endpoint mismatch'
 end
 local x1,z1=sample(1/3)
 local x2,z2=sample(2/3)
 local c1x,c2x=rebuildControls(ax,bx,x1,x2)
 local c1z,c2z=rebuildControls(az,bz,z1,z2)
 for i=1,15 do
  local t=i/16
  local u=1-t
  local x,z=sample(t)
  local px=u^3*ax+3*u*u*t*c1x+3*u*t*t*c2x+t^3*bx
  local pz=u^3*az+3*u*u*t*c1z+3*u*t*t*c2z+t^3*bz
  local dx,dz=bx-ax,bz-az
  local l2=dx*dx+dz*dz
  if l2<1 or ((x-ax)*dz-(z-az)*dx)^2>.02^2*l2 then return false,'nonstraight bridge' end
  if not ((x-px)^2+(z-pz)^2<=.001^2) then
   return false,'curve reconstruction mismatch'
  end
 end
 if not forward then c1x,c2x,c1z,c2z=c2x,c1x,c2z,c1z end
 local p=from:ToLocalDir(Vector3:new(c1x-a:GetX(),0,c1z-a:GetZ()))
 local q=to:ToLocalDir(Vector3:new(c2x-b:GetX(),0,c2z-b:GetZ()))
 local function control(v)
  local x,z=v:GetX(),v:GetZ()
  if not (math.abs(x)<128 and math.abs(z)<128 and x*x+z*z>.001) then error('invalid controls') end
  return Vector2:new(x,z)
 end
 civil:SetConnectionControlOffsets(id,control(p),control(q))
 return true
end
local bridgeRefreshQueue
function M.QueueBridgeRefresh(records)
 if #records==0 then return end
 bridgeRefreshQueue={records=records,index=1,delay=180,refreshed=0,skipped=0}
end
function M.CancelBridgeRefresh()
 bridgeRefreshQueue=nil
end
function M.AdvanceBridgeRefresh(api,committed)
 local queue=bridgeRefreshQueue
 if not queue then return end
 if queue.delay>0 then queue.delay=queue.delay-1;return end
 local civil=api.world.GetWorldAPIs().civileng
 if not civil or type(civil.SetConnectionControlOffsets)~='function' then
  M.CancelBridgeRefresh();return
 end
 for _=1,4 do
  local record=queue.records[queue.index]
  if not record then break end
  local ok,refreshed=pcall(refreshSavedBridge,civil,record,api)
  if ok and refreshed then queue.refreshed=queue.refreshed+1 else queue.skipped=queue.skipped+1 end
  queue.index=queue.index+1
 end
 if queue.index>#queue.records then
  bridgeRefreshQueue=nil
  local topology=false
  if queue.refreshed>0 then
   M.Invalidate()
   topology=M.Publish(committed,api,true)==true
   M.QueueJunctionCheck('load-refresh',committed)
  end
  pcall(api.debug.AddCrashAnnotationString,'FloatingPathsGyroRoutes/v1',
   string.format('BRIDGE LOAD REFRESH queued=%d skipped=%d topology=%s',queue.refreshed,queue.skipped,tostring(topology)))
 end
end

function M.Refresh(records,api)
 local ok,err=pcall(captureGyro,records,api)
 if not ok then api.debug.AddCrashAnnotationString("FloatingPathsGyroRoutes/v1","GYRO ERROR "..tostring(err)) end
 if menuSurveyDone and not failedKey and not pending then return true end
 M.Invalidate()
 local ok,why=M.Publish(records,api,true)
 if api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
  pcall(api.debug.AddCrashAnnotationString,'FloatingPathsGyroRoutes/v1',
        'GYRO TOPOLOGY '..(ok and 'published' or tostring(why)))
 end
 if ok then menuSurveyDone=true end
 return ok,why
end
return M
