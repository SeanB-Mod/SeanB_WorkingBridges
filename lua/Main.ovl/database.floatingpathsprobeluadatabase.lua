-- Shared bridge lifecycle database. Tracks committed spans, publishes geometry
-- to actor support and restores native connections when loading a park.
local global = _G
local api, require, pcall = global.api, global.require, global.pcall
local string, math, tostring, tonumber = global.string, global.math, global.tostring, global.tonumber
local table = require("Common.tableplus")
local type = global.type
local error = global.error
local Probe = module(...)
Probe.AddLuaPrefabs=function(add)
    local collision=require('FloatingPaths.BridgeCollision')
    collision.Register(add)
    collision.Corner.register(add)
end
local placementDiagnostics=false -- Opt in only in offline diagnostic fixtures.
local target = "PAT_Small_Bridge_Element" -- Dedicated path fallback only.
local bridgeTarget = "PAT_Small_Bridge_Element"
local bridgeWidths={PAT_Small_Bridge_Element=4,PAT_Medium_Bridge_Element=6,PAT_Large_Bridge_Element=8}
-- All internal styles use the same width-based span format and native helper.
local function installBridgeWidths()
    local styleOK,styleMap=pcall(require,'FloatingPaths.BridgeStyleMap')
    if styleOK and type(styleMap)=='table' and type(styleMap.entries)=='table' then
        for _,entry in global.ipairs(styleMap.entries)do bridgeWidths[entry.bridge]=entry.width end
    end
end
installBridgeWidths()
local function isDedicatedBridge(element) return bridgeWidths[element]~=nil end
local function isBridgeTarget(element) return isDedicatedBridge(element) end
local catalogReady,catalogError=false,'not attempted'
local function catalogFailure(why)
    catalogReady,catalogError=false,why
    if api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
        pcall(api.debug.AddCrashAnnotationString,'FloatingPathsPlacementAudit/v1','FP86 catalog unavailable '..string.sub(tostring(why),1,240))
    end
end
-- The named Paths database may not exist during Lua database bootstrap.
-- Retry only at lifecycle boundaries, never in the per-frame movement hooks.
local function installBridgeCatalog(stage)
    installBridgeWidths()
    local invoked,ok,why=pcall(function()
        return require('FloatingPaths.BridgeCatalog').Install()
    end)
    if not invoked then catalogFailure(ok);return false end
    if ok~=true then catalogFailure(why);return false end
    local stylesLoaded,styles=pcall(require,'FloatingPaths.BridgeStyles')
    if stylesLoaded and type(styles)=='table' and type(styles.Install)=='function' then
        local done,ready,reason=pcall(styles.Install)
        if not done or ready~=true then catalogFailure(reason or ready);return false end
    end
    catalogReady,catalogError=true,nil
    if api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
        pcall(api.debug.AddCrashAnnotationString,'FloatingPathsPlacementAudit/v1','FP86 catalog lifecycle-ready stage='..tostring(stage))
    end
    return true
end
Probe.Init=function() installBridgeCatalog('database-init') end
Probe.OnWorldInit=function() installBridgeCatalog('world-init') end
local spans, indices = {}, {}
local lastPublishedData
local function writeSpans()
    local lines = {"FP10\n"}
    for i = 1, #spans do lines[#lines + 1] = spans[i] .. "\n" end
    lines[#lines + 1] = "END " .. tostring(#spans) .. "\n"
    local data = table.concat(lines)
    if not api.debug or type(api.debug.AddCrashAnnotationString) ~= "function" then
        return false, "direct message API unavailable"
    end
    if data==lastPublishedData then return true end
    local ok, err = pcall(api.debug.AddCrashAnnotationString, "FloatingPathsGuestSpans/v1", data)
    if ok then lastPublishedData=data end
    return ok, err
end
-- Connection lifetimes, kept separate from candidate geometry in a preview.
local committed, candidates = {}, {}
local retired = {}
local editRefreshRemaining,editRefreshDelay,editRefreshAttempt=0,0,0
local candidateTransaction
local replacementEdits
local pendingReplacementNeighbours,recoverReplacementNeighbours
local handoffAudit
local repairBatch
local repairSeeds,repairDelay={},0
local function handoffNote(reason)
    if api.debug and api.debug.AddCrashAnnotationString then
        pcall(api.debug.AddCrashAnnotationString,'WorkingBridges/Corner8','handoff '..reason..' spans='..#committed)
    end
end
local ledgerNotice = {}
local ledgerNoticeCount = 0
local function ledgerLog(event, detail)
    if not placementDiagnostics then return end
    if ledgerNoticeCount >=256 then return end
    local line = event .. ' ' .. detail
    if ledgerNotice[line] then return end
    ledgerNotice[line] = true
    ledgerNoticeCount = ledgerNoticeCount + 1
    if api.debug and type(api.debug.AddCrashAnnotationString) == 'function' then
        pcall(api.debug.AddCrashAnnotationString, 'FloatingPathsPlacementAudit/v1', 'FP29 lifecycle ' .. string.sub(line,1,1800))
    end
end
-- The Lua module cache can release the collision module between HUD ticks.
-- Keep a strong reference for exactly the lifetime of this park ledger.
local cornerOwner
local function publishCorners(records,source)
    if not records then
        if cornerOwner then cornerOwner.reset() end
        cornerOwner=nil
        return
    end
    if not cornerOwner then
        local loaded,collision=pcall(require,'FloatingPaths.BridgeCollision')
        if not loaded or not collision.Corner then return end
        cornerOwner=collision.Corner
    end
    pcall(cornerOwner.publish,records,source or "ledger")
end
local function ledgerReset()
    publishCorners(nil)
    local auditOK,audit=pcall(require,"FloatingPaths.NavigationAudit")
    if auditOK and type(audit.Reset)=="function" then pcall(audit.Reset) end
    committed, candidates, candidateTransaction, ledgerNotice = {}, {}, nil, {}
    replacementEdits=nil;pendingReplacementNeighbours=nil;handoffAudit=nil;retired={}
    repairSeeds,repairDelay={},0
    editRefreshRemaining,editRefreshDelay,editRefreshAttempt=0,0,0
    ledgerNoticeCount = 0
end
local function ledgerPublish(forceNavigation,phase)
    -- Native support is a complete snapshot. Never send a replacement
    -- preview or a partially reconstructed set of connections to guests.
    if replacementEdits or pendingReplacementNeighbours or repairDelay>0 then return true end
    local published=false
    if handoffAudit then
        if #candidates>0 then return true end
        local ok,ready,why=pcall(handoffAudit.Publish,committed,api,true)
        if not ok or not ready then
            handoffNote('waiting network '..tostring(why or ready))
            return true
        end
        handoffAudit=nil
        published=true;handoffNote('verified')
    end
    spans, indices = {}, {}
    for _, record in global.ipairs(committed) do
        if not (replacementEdits and replacementEdits.oldKeys[record.key]) then
            indices[record.key] = #spans + 1
            spans[#spans+1] = record.line
        end
    end
    for _, record in global.ipairs(candidates) do
        local i = indices[record.key]
        if i then spans[i] = record.line
        elseif #spans < 128 then
            indices[record.key] = #spans + 1
            spans[#spans+1] = record.line
        end
    end
    local ok, reason = writeSpans()
    if ok and #candidates==0 and not replacementEdits then publishCorners(committed) end
    local auditOK,audit=pcall(require,"FloatingPaths.NavigationAudit")
    if not published and ok and auditOK and type(audit.Publish)=="function" then pcall(audit.Publish,committed,api,forceNavigation) end
    if ok and auditOK and #candidates==0 and audit.QueueJunctionCheck then
        Probe.junctionAudit=audit
        audit.QueueJunctionCheck(phase or 'edit',committed)
    end
    if not ok then ledgerLog('publish-failed', tostring(reason)) end
    return ok, reason
end
local function ledgerLiveAPI(record)
    if api.world and type(api.world.GetWorldAPIs)=='function' then
        local ok,world=pcall(api.world.GetWorldAPIs)
        if ok and world and world.civileng then return world.civileng end
    end
    return record.civileng
end
local function ledgerProbe(record,activeCheck)
    local c=activeCheck and ledgerLiveAPI(record) or record.civileng
    if not c or type(c.IsConnection)~='function' then return nil end
    local ok,live=pcall(c.IsConnection,c,record.entity)
    if not ok or type(live)~='boolean' then return nil end
    if not live or not activeCheck then return live end
    if type(c.GetConnectionJunctions)~='function' or type(c.GetJunctionConnections)~='function' then return live end
    local success,attached=pcall(function()
        -- IsConnection MUST precede this unsafe native endpoint lookup.
        local a,b=c:GetConnectionJunctions(record.entity)
        if not a or not b then return nil end
        if type(c.IsJunction)=='function' then
            local av,bv=c:IsJunction(a),c:IsJunction(b)
            if av==false or bv==false then return false end
            if av~=true or bv~=true then return nil end
        end
        local function member(id,other)
            local t=c:GetJunctionConnections(id);if type(t)~='table' then return nil end
            local count=0
            for connection,neighbour in global.pairs(t)do
                count=count+1;if count>64 then return nil end
                if tostring(connection)==record.key and tostring(neighbour)==tostring(other) then return true end
            end
            return false
        end
        local first,last=member(a,b),member(b,a)
        if first==true and last==true then record.anchorA,record.anchorB=a,b;return true end
        if first==false and last==false then return false end
        return nil -- one-sided/in-flight topology is not authoritative deletion
    end)
    if not success then return nil end
    if attached==true then record.civileng=c end
    return attached
end
local function ledgerRetire(record)
    for i,r in global.ipairs(retired)do if r.key==record.key then retired[i]=record;return end end
    if #retired>=128 then table.remove(retired,1) end
    record.rebindChecks=6
    retired[#retired+1]=record
end
local function ledgerRestorable(record)
    local c=ledgerLiveAPI(record)
    if not c or type(c.GetConnectionJunctions)~='function' then return false end
    local ok,valid=pcall(function()
        if c:IsConnection(record.entity)~=true then return false end
        local a,b=c:GetConnectionJunctions(record.entity)
        local p=api.transform.CalculateWorldTransform(a):GetPos();local q=api.transform.CalculateWorldTransform(b):GetPos()
        local g={};for value in record.line:gmatch('[^%s]+')do if value~='S' then g[#g+1]=tonumber(value) end end
        if #g~=7 then return false end
        if type(c.GetConnectionNetworkElementWidth)=='function' then
            local _,element,width=c:GetConnectionNetworkElementWidth(record.entity)
            if element~=record.element or type(width)~='number' or math.abs(width-g[7]*2)>.02 then return false end
        end
        local function close(v,x,y,z)return math.abs(v:GetY()-y)<=.02 and (v:GetX()-x)^2+(v:GetZ()-z)^2<=.25*.25 end
        return (close(p,g[1],g[2],g[3]) and close(q,g[4],g[5],g[6]))or(close(q,g[1],g[2],g[3])and close(p,g[4],g[5],g[6]))
    end)
    return ok and valid==true
end
local function ledgerReconcile(activeCheck)
    if replacementEdits then return 0 end
    local kept, removed, verified, unknown = {}, 0, 0, 0
    for _, record in global.ipairs(committed) do
        local live = ledgerProbe(record,activeCheck)
        if live == false and record.verified and not (replacementEdits and replacementEdits.oldKeys[record.key]) then
            removed = removed + 1
            ledgerLog('removed', 'id=' .. record.key)
            ledgerRetire(record)
        else
            if live == true then record.verified = true;verified = verified + 1
            else unknown = unknown + 1 end
            kept[#kept+1] = record
        end
    end
    local restored=0
    if activeCheck then
        local waiting,seen={},{};for _,record in global.ipairs(kept)do seen[record.key]=true end
        for _,record in global.ipairs(retired)do
            if not seen[record.key] and #kept<128 and ledgerProbe(record,true)==true and ledgerRestorable(record) then
                record.verified=true;kept[#kept+1]=record;seen[record.key]=true;restored=restored+1
            elseif not seen[record.key] then waiting[#waiting+1]=record end
        end
        retired=waiting
    end
    if activeCheck and repairBatch and #retired>0 then
        local ok,count,missing=pcall(repairBatch,kept)
        if ok then
            restored=restored+count
            if missing==0 then repairDelay=0
            elseif removed>0 and not pendingReplacementNeighbours and editRefreshRemaining>0 then repairDelay=math.min(2,editRefreshRemaining) end
        else handoffNote('rebind error '..tostring(count)) end
    end
    committed = kept
    ledgerLog('reconcile' , 'committed=' .. tostring(#kept) .. ' live=' .. tostring(verified) .. ' unverified=' .. tostring(unknown) .. ' removed=' .. tostring(removed))
    return removed+restored
end
local function ledgerStage(mode, civileng, entity, line, element)
    local preview = mode.tActiveData and mode.tActiveData.undoPreview
    if preview == nil then
        ledgerLog('candidate-rejected', 'missing active preview')
        return false, 'no active preview'
    end
    local transaction = mode.tActiveData.changeListHierarchy or mode.tActiveData
    if candidateTransaction ~= transaction then
        candidates, candidateTransaction = {}, transaction
    end
    local key, found = tostring(entity), false
    for _, record in global.ipairs(candidates) do
        if record.key == key then record.line = line;record.element=element or target;found = true;break end
    end
    if not found then
        local total, seen = 0, {}
        for _, record in global.ipairs(committed) do
            if not (replacementEdits and replacementEdits.oldKeys[record.key]) then total=total+1;seen[record.key] = true end
        end
        for _, record in global.ipairs(candidates) do if not seen[record.key] then total=total+1;seen[record.key]=true end end
        if not seen[key] and total >=128 then return false, '128-span capacity reached' end
        candidates[#candidates+1] = {key=key,entity=entity,line=line,civileng=civileng,verified=false,element=element or target}
    end
    ledgerLog('candidate', 'id=' .. key .. ' preview=' .. tostring(preview))
    return ledgerPublish()
end
local function ledgerFinish(transaction, success, cancelled)
    local auditOK,audit=pcall(require,'FloatingPaths.NavigationAudit')
    local forceNavigation=success==true and transaction~=nil
    if forceNavigation and auditOK and type(audit.Invalidate)=='function' then pcall(audit.Invalidate) end
    if cancelled and auditOK and type(audit.RetryDue)=='function' then
        local ok,due=pcall(audit.RetryDue);forceNavigation=ok and due==true or forceNavigation
    end
    if replacementEdits and replacementEdits.transaction==transaction then
        if success then
            if replacementEdits.neighbourBatch then
                pendingReplacementNeighbours=pendingReplacementNeighbours or {}
                for _,request in global.ipairs(replacementEdits.neighbourBatch) do
                    pendingReplacementNeighbours[#pendingReplacementNeighbours+1]=request
                end
                -- Retry even when the editor emits no secondary network event.
                editRefreshRemaining,editRefreshDelay,editRefreshAttempt=5,1,0
                if auditOK and type(audit.Publish)=='function' then handoffAudit=audit end
            end
            local kept={}
            for _,record in global.ipairs(committed) do
                if not replacementEdits.oldKeys[record.key] then kept[#kept+1]=record
                elseif record.verified then ledgerRetire(record) end
            end
            committed=kept
        end
        -- A failed commit can be retried in the same preview. Keep its old
        -- records protected until the preview is cancelled or committed.
        if success or cancelled then replacementEdits=nil end
    end
    if forceNavigation then ledgerReconcile(true) end
    if transaction ~= nil and transaction == candidateTransaction then
        if success == true then
            for _, candidate in global.ipairs(candidates) do
                candidate.verified = ledgerProbe(candidate,true) == true
                local found = false
                for i, record in global.ipairs(committed) do
                    if record.key == candidate.key then committed[i]=candidate;found=true;break end
                end
                if not found then committed[#committed+1]=candidate end
                ledgerLog('committed', 'id=' .. candidate.key .. ' live=' .. tostring(candidate.verified))
            end
        else
            ledgerLog('discarded-preview', 'transaction=' .. tostring(transaction) .. ' candidates=' .. tostring(#candidates))
        end
        if success or cancelled or not replacementEdits then candidates, candidateTransaction = {}, nil end
    end
    if not replacementEdits and pendingReplacementNeighbours and recoverReplacementNeighbours then
        recoverReplacementNeighbours()
    end
    return ledgerPublish(forceNavigation)
end
local function ledgerBeforeBuild(activeCheck)
    local removed = ledgerReconcile(activeCheck)
    if removed > 0 then ledgerPublish(true) end
end
local function ledgerCall(fn, ...)
    local ok, reason = pcall(fn, ...)
    if not ok then ledgerLog('error', tostring(reason)) end
    return ok, reason
end

local unpackResults = global.unpack or table.unpack
local function packResults(...) return {n = global.select('#', ...), ...} end

-- Completed native edits can update adjacency after the API returns.
-- No survey while idle: four coalesced post-edit checks, then stop.
local function scheduleNetworkEdit()
    if #committed==0 and #retired==0 then return end
    editRefreshRemaining,editRefreshDelay,editRefreshAttempt=4,1,0
end
local function advanceNetworkEdits()
    if editRefreshRemaining==0 or replacementEdits or #candidates>0 then return end
    editRefreshDelay=editRefreshDelay-1;if editRefreshDelay>0 then return end
    if repairDelay>0 then repairDelay=repairDelay-1 end
    editRefreshRemaining=editRefreshRemaining-1;editRefreshAttempt=editRefreshAttempt+1
    editRefreshDelay=4^editRefreshAttempt
    if pendingReplacementNeighbours and recoverReplacementNeighbours then
        ledgerCall(recoverReplacementNeighbours)

    end
    ledgerCall(ledgerReconcile,true);ledgerCall(ledgerPublish,true)
    if editRefreshRemaining==0 and (pendingReplacementNeighbours or handoffAudit) then
        -- No permanent support for a demolished path. Retain only positively
        -- confirmed live connections if the engine never finishes the edit.
        handoffNote('retry limit, reconciling live connections')
        local kept={}
        for _,record in global.ipairs(committed) do
            if ledgerProbe(record,true)==true and (record.verified or ledgerRestorable(record)) then
                record.verified=true;kept[#kept+1]=record
            end
        end
        committed=kept;pendingReplacementNeighbours=nil;handoffAudit=nil
        ledgerCall(ledgerPublish,true)
    end
end
local hybridDeckTick
local hybridRetryRemaining=0
local loadRefreshAudit
local cornerDelay=0
local cornerBlocked=false
local function cornerTick(source)
    cornerDelay=cornerDelay-1
    if cornerDelay<=0 then
        cornerDelay=45
        if #candidates==0 and not replacementEdits and repairDelay==0 and not pendingReplacementNeighbours and not handoffAudit then
            cornerBlocked=false
            publishCorners(committed,source)
        elseif not cornerBlocked then
            cornerBlocked=true
            pcall(api.debug.AddCrashAnnotationString,'WorkingBridges/Corner8',
                'preview pending records='..#committed..' candidates='..#candidates..' replacement='..tostring(replacementEdits~=nil))
        end
    end
end
local function advanceHybridDecks()
    cornerTick("hud")
    if loadRefreshAudit then loadRefreshAudit.AdvanceBridgeRefresh(api,committed) end
    if Probe.junctionAudit and #candidates==0 and not replacementEdits and not pendingReplacementNeighbours and not handoffAudit and repairDelay==0 then
        local ok,more=pcall(Probe.junctionAudit.AdvanceJunctionCheck,api,committed)
        if not ok or not more then Probe.junctionAudit=nil end
    end
    if hybridRetryRemaining>0 then hybridRetryRemaining=hybridRetryRemaining-1;return end
    if not hybridDeckTick then
        local ok,hook=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if not ok or type(hook)~='table' or type(hook.HybridTick)~='function' then hybridRetryRemaining=60;return end
        hybridDeckTick=hook.HybridTick
    end
    pcall(hybridDeckTick,committed,api)
end
local editHUDWrapped=global.setmetatable({}, {__mode='k'})
local function installNetworkHUD(hud)
    if type(hud)~='table' then return end
    for _,name in global.ipairs({'AdvanceCoroutines','TimeControlStepBack','TimeControlStepForward'})do
        local original=hud[name]
        if type(original)=='function' and not editHUDWrapped[original] then
            local wrapper=function(self,...)
                if name=='AdvanceCoroutines' and editRefreshRemaining==0 then advanceHybridDecks();return original(self,...) end
                local result=packResults(original(self,...))
                if name=='AdvanceCoroutines' then advanceNetworkEdits();advanceHybridDecks() else scheduleNetworkEdit() end
                return unpackResults(result,1,result.n)
            end
            editHUDWrapped[wrapper]=true;hud[name]=wrapper
        end
    end
end
local function completedNetworkEdit(result,preview)
    if preview==nil or result[1]==false then return end
    scheduleNetworkEdit()
    cornerDelay=1
    -- Rebind the entire edited chain before publishing any corner removal.
    -- Placement observers own their candidates until the enclosing commit
    -- returns. Demolition has no bridge candidates and can reconcile now.
    if candidateTransaction==nil and replacementEdits==nil then
        ledgerCall(ledgerReconcile,true);ledgerCall(ledgerPublish,true)
    end
end

-- ACSE's OnWorldSave/OnWorldLoad share its namespaced park-save table.
-- SaveEntityID/LoadEntityID bind records to the engine's saved entity references.
local persistenceKey = 'FloatingPathsGuestDecks'
local persistenceNotices = 0
local persistencePending, persistenceOwner
local persistenceAuditRecords,persistenceAuditOwner={},nil
local persistenceWriteAudit
local persistenceSaveJunctions
local function persistenceLog(event, detail)
    if not placementDiagnostics then return end
    if persistenceNotices >=64 then return end
    persistenceNotices=persistenceNotices+1
    if api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
        pcall(api.debug.AddCrashAnnotationString,'FloatingPathsPlacementAudit/v1',
            'FP31 persistence '..event..' '..string.sub(tostring(detail),1,1800))
    end
end
local function persistenceArray(values, limit)
    if type(values)~='table' or #values>limit then return false end
    local count=0
    for k in global.pairs(values) do
        if type(k)~='number' or k<1 or k>#values or k~=math.floor(k) then return false end
        count=count+1
    end
    return count==#values
end
local function persistenceGeometry(values)
    if not persistenceArray(values,7) or #values~=7 then error('invalid geometry shape') end
    local copy={}
    for i=1,7 do
        local n=values[i]
        if type(n)~='number' or n~=n or n==math.huge or n==-math.huge or math.abs(n)>1000000 then error('invalid geometry value') end
        copy[i]=n
    end
    local dx,dz=copy[4]-copy[1],copy[6]-copy[3]
    if dx*dx+dz*dz<1 or dx*dx+dz*dz>1000000 or copy[7]<=0 or copy[7]>20 then error('invalid span dimensions') end
    return copy
end
local function persistenceDecodeLine(line)
    local values={}
    for token in string.gmatch(line,'%S+') do values[#values+1]=token end
    if values[1]~='S' or #values~=8 then error('invalid recorded line') end
    local geometry={}
    for i=1,7 do geometry[i]=tonumber(values[i+1]) end
    return persistenceGeometry(geometry)
end
local function persistenceLine(g)
    return string.format('S %.6f %.6f %.6f %.6f %.6f %.6f %.6f',g[1],g[2],g[3],g[4],g[5],g[6],g[7])
end
local function persistenceAPIs()
    if not api.world or type(api.world.GetWorldAPIs)~='function' then error('world APIs unavailable') end
    local world=api.world.GetWorldAPIs()
    if not world or not world.worldserialisation or not world.civileng then error('serialization/civileng unavailable') end
    return world.worldserialisation,world.civileng
end
local function persistenceSave(save)
    if type(save)~='table' then error('save table unavailable') end
    local serial,civileng=persistenceAPIs()
    ledgerBeforeBuild(true)
    local entries={}
    for _,record in global.ipairs(committed) do
        local live=civileng:IsConnection(record.entity)
        if live==nil then error('connection validation unavailable during save') end
        if live or (replacementEdits and replacementEdits.oldKeys[record.key]) then
            local entity=serial:SaveEntityID(record.entity)
            if entity==nil or entity==false then error('entity reference could not be saved') end
            local entry={entity=entity,element=record.element or target,geometry=persistenceDecodeLine(record.line)}
            local anchorOK,anchors=pcall(persistenceSaveJunctions,record,serial,civileng)
            if anchorOK and anchors then entry.junctions=anchors end
            entries[#entries+1]=entry
        end
    end
    save[persistenceKey]={schema=1,status='complete',spans=entries}
    persistenceWriteAudit(save[persistenceKey],serial,civileng)
    persistenceLog('saved','spans='..tostring(#entries)..' candidates-excluded='..tostring(#candidates))
end
local function persistenceLoad(load)
    lastPublishedData=nil
    -- Every load starts empty: missing/unsupported data must not leak another park.
    persistencePending,persistenceOwner=nil,nil
    persistenceAuditRecords,persistenceAuditOwner={},nil
    ledgerReset();spans,indices={},{};writeSpans()
    if type(load)~='table' then error('load table unavailable') end
    local block=load[persistenceKey]
    if block==nil then persistenceLog('load-absent','older save; runtime spans remain empty');return end
    if type(block)~='table' or block.schema~=1 or block.status~='complete' then error('unsupported/incomplete park deck data') end
    if not persistenceArray(block.spans,128) then error('invalid saved span array') end
    local serial,civileng=persistenceAPIs()
    local restored,seen={},{}
    for _,entry in global.ipairs(block.spans) do
        if type(entry)=='table' and type(entry.element)=='string' and not isDedicatedBridge(entry.element) then
            -- Restore only this mod's dedicated element classes. Other entries
            -- never reach native ID remapping, span publication or entity edits.
        else
        if type(entry)~='table' or not isBridgeTarget(entry.element) or entry.entity==nil or entry.entity==false then error('invalid saved span record') end
        local geometry=persistenceGeometry(entry.geometry)
        local expected=bridgeWidths[entry.element]
        if expected and math.abs(geometry[7]*2-expected)>.02 then error('saved bridge width does not match its type') end
        local entity=serial:LoadEntityID(entry.entity)
        if type(entity)~='number' or entity~=entity or entity<=0 or entity==math.huge or entity~=math.floor(entity) then error('invalid remapped entity') end
        local key=tostring(entity)
        if seen[key] then error('duplicate remapped entity') end
        seen[key]=true
        local anchors
        if persistenceArray(entry.junctions,2) and #entry.junctions==2 then
            anchors={}
            for i=1,2 do
                local ok,id=pcall(serial.LoadEntityID,serial,entry.junctions[i])
                if not ok or type(id)~='number' or id~=id or id<=0 or id==math.huge or id~=math.floor(id) then anchors=nil;break end
                anchors[i]=id
            end
            if anchors and anchors[1]==anchors[2] then anchors=nil end
        end
        restored[#restored+1]={key=key,entity=entity,line=persistenceLine(geometry),civileng=civileng,
            verified=false,loadedGeometry=geometry,loadedJunctions=anchors,element=entry.element}
        end
    end
    -- Publish early enough for native source classification during world load.
    -- These are engine-remapped save references, not raw IDs or diagnostic seeds.
    committed=restored;persistencePending,persistenceOwner=restored,serial;ledgerPublish(false,'restore')
    persistenceLog('restored','spans='..tostring(#restored)..' engine-remapped; awaiting activation validation')
end
local function persistenceMatches(record,civileng)
    local g=record.loadedGeometry
    local expected='expected='..tostring(record.element or target)..' width='..tostring(g[7]*2)
    if civileng:IsConnection(record.entity)~=true then return false,'not-connection',expected end
    local _,element,width=civileng:GetConnectionNetworkElementWidth(record.entity)
    local detail=expected..' actual='..tostring(element)..' width='..tostring(width)
    if element~=(record.element or target) then return false,'element',detail end
    if type(width)~='number' or math.abs(width*.5-g[7])>.02 then return false,'width',detail end
    local a,b=civileng:GetConnectionJunctions(record.entity)
    if not a or not b then return false,'junctions',detail..' a='..tostring(a)..' b='..tostring(b) end
    local p=api.transform.CalculateWorldTransform(a):GetPos()
    local q=api.transform.CalculateWorldTransform(b):GetPos()
    local function close(pos,x,z)
        local dx,dz=pos:GetX()-x,pos:GetZ()-z
        return dx*dx+dz*dz<=.25*.25
    end
    -- Preserve saved deck Y even if the rendered path/loaded terrain is lower.
    record.anchorA,record.anchorB=a,b
    local match=(close(p,g[1],g[3]) and close(q,g[4],g[6])) or (close(q,g[1],g[3]) and close(p,g[4],g[6]))
    detail=detail..string.format(' savedXZ=%.6f,%.6f:%.6f,%.6f actualXYZ=%.6f,%.6f,%.6f:%.6f,%.6f,%.6f',
        g[1],g[3],g[4],g[6],p:GetX(),p:GetY(),p:GetZ(),q:GetX(),q:GetY(),q:GetZ())
    return match,match and 'match' or 'endpoints',detail
end
persistenceSaveJunctions=function(record,serial,civileng)
    if type(civileng.GetConnectionJunctions)~='function' then return nil end
    local g=persistenceDecodeLine(record.line)
    local check={entity=record.entity,element=record.element,loadedGeometry=g}
    if persistenceMatches(check,civileng)~=true then return nil end
    local a,b=civileng:GetConnectionJunctions(record.entity)
    local p=api.transform.CalculateWorldTransform(a):GetPos()
    local dx,dz=p:GetX()-g[1],p:GetZ()-g[3]
    if dx*dx+dz*dz>.25*.25 then a,b=b,a end
    local first,last=serial:SaveEntityID(a),serial:SaveEntityID(b)
    if first==nil or first==false or last==nil or last==false then return nil end
    return {first,last}
end

-- Replacement preview IDs can deserialize as non-connections. Recover only
-- through saved junction references or already validated bridge neighbours.
-- Expansion follows matching missing saved spans, never arbitrary park paths.
local function persistenceRecover(pending,kept,civileng,editSeeds)
    if #pending==0 or type(civileng.GetJunctionConnections)~='function' then return 0 end
    local queue,seedByID,views,origins,used={},{},{},{},{}
    local cursor,edges,recovered=1,0,0
    local function close(x,z,a,b)local dx,dz=x-a,z-b;return dx*dx+dz*dz<=.25*.25 end
    local function seed(id,x,y,z)
        if type(id)~='number' or id~=id or id<=0 or id==math.huge or id~=math.floor(id) then return end
        if editSeeds and civileng:IsJunction(id)~=true then return end
        local old=seedByID[id]
        if old then
            if math.abs(old.y-y)>.02 then old.ambiguous=true end
            return
        end
        if #queue>=256 then return end
        local ok,px,pz=pcall(function()
            local pos=api.transform.CalculateWorldTransform(id):GetPos()
            return pos:GetX(),pos:GetZ()
        end)
        if not ok or type(px)~='number' or type(pz)~='number' or not close(px,pz,x,z) then return end
        local item={id=id,x=x,y=y,z=z};queue[#queue+1]=item;seedByID[id]=item
    end
    local function seedRecord(record,a,b,p)
        local g=record.loadedGeometry or persistenceDecodeLine(record.line)
        if not close(p:GetX(),p:GetZ(),g[1],g[3]) then a,b=b,a end
        seed(a,g[1],g[2],g[3]);seed(b,g[4],g[5],g[6])
    end
    for _,record in global.ipairs(kept) do
        used[record.key]=true
        pcall(function()
            if civileng:IsConnection(record.entity)~=true then return end
            local a,b=civileng:GetConnectionJunctions(record.entity)
            local p=api.transform.CalculateWorldTransform(a):GetPos()
            seedRecord(record,a,b,p)
        end)
    end
    for _,entry in global.ipairs(pending) do
        local record=entry.record
        if entry.reason=='not-connection' and record.loadedJunctions then
            local g=record.loadedGeometry
            seed(record.loadedJunctions[1],g[1],g[2],g[3]);seed(record.loadedJunctions[2],g[4],g[5],g[6])
        end
    end
    -- If both old junctions were recreated, the first ID returned by the
    -- editor is an entry point to the chain, not an exhaustive list of it.
    if editSeeds then
        for _,id in global.ipairs(editSeeds) do
            if civileng:IsConnection(id)==true then
                local _,element=civileng:GetConnectionNetworkElementWidth(id)
                if isDedicatedBridge(element) then
                    local a,b=civileng:GetConnectionJunctions(id)
                    for _,j in global.ipairs({a,b}) do
                        if civileng:IsJunction(j)==true then
                            local p=api.transform.CalculateWorldTransform(j):GetPos()
                            seed(j,p:GetX(),p:GetY(),p:GetZ())
                        end
                    end
                end
            end
        end
    end
    local function inspect(id)
        if civileng:IsConnection(id)~=true then return nil end
        local _,element,width=civileng:GetConnectionNetworkElementWidth(id)
        local expected=bridgeWidths[element]
        if not expected or type(width)~='number' or math.abs(width-expected)>.02 then return nil end
        local a,b=civileng:GetConnectionJunctions(id)
        if not a or not b then return nil end
        local p=api.transform.CalculateWorldTransform(a):GetPos()
        local q=api.transform.CalculateWorldTransform(b):GetPos()
        return {id=id,key=tostring(id),element=element,width=width,a=a,b=b,p=p,q=q}
    end
    local function matches(record,view)
        local g=record.loadedGeometry
        if editSeeds then
            local function endpoint(v,i)
                local dx,dz=v:GetX()-g[i],v:GetZ()-g[i+2]
                return dx*dx+dz*dz<=.02*.02 and math.abs(v:GetY()-g[i+1])<=.02
            end
            if not ((endpoint(view.p,1) and endpoint(view.q,4)) or
                    (endpoint(view.p,4) and endpoint(view.q,1))) then return false end
            if not ledgerProbe({entity=view.id,key=view.key,civileng=civileng},true) then return false end
        elseif view.element~=record.element or math.abs(view.width-g[7]*2)>.02 then return false end
        if not ((close(view.p:GetX(),view.p:GetZ(),g[1],g[3]) and close(view.q:GetX(),view.q:GetZ(),g[4],g[6])) or
                (close(view.q:GetX(),view.q:GetZ(),g[1],g[3]) and close(view.p:GetX(),view.p:GetZ(),g[4],g[6]))) then return false end
        for _,origin in global.ipairs(origins[view.id] or {}) do
            if not origin.ambiguous and
               ((close(origin.x,origin.z,g[1],g[3]) and math.abs(origin.y-g[2])<=.02) or
                (close(origin.x,origin.z,g[4],g[6]) and math.abs(origin.y-g[5])<=.02)) then return true end
        end
        return false
    end
    while cursor<=#queue and edges<512 do
        -- Collect an entire frontier before choosing any reference. Competing
        -- matches must be rejected rather than whichever neighbour was first.
        local stop=#queue
        while cursor<=stop and edges<512 do
            local origin=queue[cursor];cursor=cursor+1
            if not origin.ambiguous then
                local ok,neighbours=pcall(civileng.GetJunctionConnections,civileng,origin.id)
                if ok and type(neighbours)=='table' then
                    local count=0
                    for id,other in global.pairs(neighbours) do
                        count=count+1;edges=edges+1
                        -- A partial neighbour list cannot establish uniqueness.
                        if count>64 or edges>=512 then return recovered end
                        if type(id)=='number' and id>0 and id==math.floor(id) and not used[tostring(id)] then
                            if views[id]==nil then
                                local readOK,view=pcall(inspect,id);views[id]=readOK and view or false
                            end
                            local view=views[id]
                            if view and ((view.a==origin.id and view.b==other) or (view.b==origin.id and view.a==other)) then
                                origins[id]=origins[id] or {};origins[id][#origins[id]+1]=origin
                            end
                        end
                    end
                end
            end
        end
        local proposals,owners={},{}
        for _,entry in global.ipairs(pending) do
            if not entry.recovered and entry.reason=='not-connection' then
                local one,total=nil,0
                for id,view in global.pairs(views) do
                    if view and not used[view.key] and matches(entry.record,view) then
                        total=total+1;one=view;owners[id]=(owners[id] or 0)+1
                    end
                end
                if total==1 then proposals[entry]=one end
            end
        end
        local progress=false
        for _,entry in global.ipairs(pending) do
            local view=proposals[entry]
            if view and owners[view.id]==1 then
                local record=entry.record
                record.anchorA,record.anchorB=view.a,view.b
                if editSeeds then
                    record.element=view.element
                    record.loadedGeometry[7]=view.width*.5
                    record.line=persistenceLine(record.loadedGeometry)
                end
                record.entity,record.key,record.civileng,record.verified=view.id,view.key,civileng,true
                entry.recovered=true;entry.audit.accepted=true
                entry.audit.recoveredRecord={key=view.key,entity=view.id,element=record.element,loadedGeometry=record.loadedGeometry}
                kept[#kept+1]=record;used[view.key]=true;recovered=recovered+1;progress=true
                seedRecord(record,view.a,view.b,view.p)
            end
        end
        if not progress then break end
    end
    return recovered
end
-- Work on copies. Only rebind recently retired, verified deck footprints.
-- The same bounded frontier walk used for loading handles turns and chains.
repairBatch=function(kept)
    local pending,live={},{}
    for _,r in global.ipairs(kept) do live[r.key]=true end
    for _,old in global.ipairs(retired) do
        if (old.rebindChecks or 0)>0 and not live[old.key] then
            old.rebindChecks=old.rebindChecks-1
            local g=persistenceDecodeLine(old.line)
            local copy={previousKey=old.key,element=old.element,loadedGeometry=g}
            local c=ledgerLiveAPI(old)
            if c and old.anchorA and old.anchorB then
                local anchors={}
                for _,j in global.ipairs({old.anchorA,old.anchorB}) do
                    if c:IsJunction(j)==true then
                        local pos=api.transform.CalculateWorldTransform(j):GetPos()
                        local dx,dz=pos:GetX()-g[1],pos:GetZ()-g[3]
                        anchors[dx*dx+dz*dz<.0625 and 1 or 2]=j
                    end
                end
                copy.loadedJunctions=anchors
            end
            pending[#pending+1]={record=copy,reason='not-connection',audit={},old=old}
        end
    end
    if #pending==0 then return 0,0 end
    local c=ledgerLiveAPI(pending[1].old)
    if not c then return 0,#pending end
    local rebuilt={}
    for _,r in global.ipairs(kept) do rebuilt[#rebuilt+1]=r end
    local count=persistenceRecover(pending,rebuilt,c,repairSeeds)
    if #rebuilt>128 then return 0,#pending end
    for _,entry in global.ipairs(pending) do
        if entry.recovered then
            entry.old.rebindChecks=0
            local r=entry.record
            r.loadedGeometry=nil;r.loadedJunctions=nil
            kept[#kept+1]=r
            handoffNote('rebound '..entry.old.key..' -> '..r.key)
        end
    end
    return count,#pending-count
end
-- Bounded park-save evidence, not a hot-path diagnostic. Strict connection
-- validation remains in force; a missing-reference recovery is reported too.
-- Recheck only rejected references during an explicit save to distinguish
-- load-order readiness from a persistent identity/geometry mismatch.
persistenceWriteAudit=function(block,serial,civileng)
    if serial~=persistenceAuditOwner then return end
    local lines={'FP70_RESTORE_AUDIT_V1\n'}
    local accepted,rejected,described,recovered=0,0,0,0
    for _,entry in global.ipairs(persistenceAuditRecords) do
        if entry.accepted then accepted=accepted+1 else rejected=rejected+1 end
        if entry.recoveredRecord then recovered=recovered+1 end
        if (not entry.accepted or entry.recoveredRecord) and described<32 then
            described=described+1
            local record=entry.recoveredRecord or entry.record
            lines[#lines+1]='ACTIVATE id='..entry.record.key..' reason='..entry.reason..' '..string.sub(entry.detail,1,480)..'\n'
            if entry.recoveredRecord then lines[#lines+1]='RECOVER from='..entry.record.key..' to='..record.key..'\n' end
            local ok,valid,reason,detail=pcall(persistenceMatches,record,civileng)
            if not ok then valid,reason,detail=false,'query-error',tostring(valid) end
            lines[#lines+1]='SAVE-CHECK id='..record.key..' accepted='..tostring(valid)..' reason='..tostring(reason)..' '..string.sub(tostring(detail),1,480)..'\n'
        end
    end
    lines[#lines+1]='SUMMARY loaded='..tostring(#persistenceAuditRecords)..' accepted='..tostring(accepted)..' rejected='..tostring(rejected)..' described='..tostring(described)..' recovered='..tostring(recovered)..'\n'
    block.restoreAudit=string.sub(table.concat(lines),1,48000)
end
local function persistenceActivate()
    local serial,civileng=persistenceAPIs()
    if persistenceAuditOwner~=serial then persistenceAuditRecords,persistenceAuditOwner={},serial end
    -- Some lifecycle orders configure after loading the client block. Reapply
    -- only the just-loaded records belonging to this serialization instance.
    if persistencePending then
        if #committed==0 and #persistencePending>0 and persistenceOwner==serial then
            committed=persistencePending
            persistenceLog('restored-at-activation','configure followed load; spans='..tostring(#committed))
        end
        persistencePending,persistenceOwner=nil,nil
    end
    local kept,pending,validated,rejected={},{},0,0
    for _,record in global.ipairs(committed) do
        if record.loadedGeometry then
            local auditRecord={key=record.key,entity=record.entity,element=record.element,loadedGeometry=record.loadedGeometry}
            local ok,valid,reason,detail=pcall(persistenceMatches,record,civileng)
            if not ok then valid,reason,detail=false,'query-error',tostring(valid) end
            local audit={record=auditRecord,accepted=ok and valid==true,reason=tostring(reason),detail=tostring(detail)}
            persistenceAuditRecords[#persistenceAuditRecords+1]=audit
            if ok and valid then
                record.verified=true;record.civileng=civileng
                kept[#kept+1]=record;validated=validated+1
            else rejected=rejected+1;pending[#pending+1]={record=record,reason=tostring(reason),audit=audit} end
        else kept[#kept+1]=record end
    end
    local repaired=persistenceRecover(pending,kept,civileng)
    validated,rejected=validated+repaired,rejected-repaired
    local refresh={}
    for _,record in global.ipairs(kept) do
        if record.loadedGeometry and record.verified then
            refresh[#refresh+1]={entity=record.entity,element=record.element,line=record.line}
        end
    end
    for _,record in global.ipairs(kept) do record.loadedGeometry=nil;record.loadedJunctions=nil end
    -- Activation can clear native support even when remapped span IDs are unchanged.
    local auditOK,nav=pcall(require,'FloatingPaths.NavigationAudit')
    if auditOK and nav.Reset then nav.Reset() end
    committed=kept;ledgerPublish(true,'activation')
    if #refresh>0 then
        local available,audit=pcall(require,'FloatingPaths.NavigationAudit')
        if available and type(audit.QueueBridgeRefresh)=='function' then
            loadRefreshAudit=audit
            audit.QueueBridgeRefresh(refresh)
        end
    end
    persistenceLog('activation','validated='..tostring(validated)..' rejected='..tostring(rejected)..' active='..tostring(#committed))
end
Probe.OnWorldSave=function(save)
    local ok,err=pcall(persistenceSave,save)
    if not ok then
        if type(save)=='table' then save[persistenceKey]={schema=1,status='error',spans={}} end
        persistenceLog('save-error',err)
    end
end
local function waterWorld(event)
    if api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
        pcall(api.debug.AddCrashAnnotationString,'FloatingPathsWaterWorld/v1',event)
    end
end

local connectivityMessage,connectivitySamples
local function connectivityLog(text)
    pcall(api.debug.AddCrashAnnotationString,'FloatingPathsGyroRoutes/v1','GUEST CONNECTIVITY '..text)
end
local function onConnectivityChanged(messages)
    cornerDelay=1
    if type(messages)~='table' or connectivitySamples>=32 then return end
    for _,message in global.pairs(messages) do
        if connectivitySamples>=32 then break end
        if type(message)=='table' then
            local fields={}
            for key,value in global.pairs(message) do
                if #fields>=16 then break end
                if type(value)=='boolean' or type(value)=='number' or type(value)=='userdata' then
                    fields[#fields+1]=tostring(key)..'='..string.sub(tostring(value),1,64)
                end
            end
            connectivitySamples=connectivitySamples+1
            connectivityLog(table.concat(fields,' '))
        end
    end
end
local function startConnectivityCapture()
    if connectivityMessage then return end
    local messages=api.messaging
    local kind=messages and messages.MsgType_GuestDestinationConnectivityChangedMessage
    if not kind or type(messages.RegisterReceiver)~='function' then
        connectivityLog('notification unavailable')
        return
    end
    connectivitySamples=0
    local ok=pcall(messages.RegisterReceiver,kind,onConnectivityChanged)
    if ok then connectivityMessage=kind end
    connectivityLog(ok and 'receiver active' or 'receiver registration failed')
end
local function stopConnectivityCapture()
    if not connectivityMessage then return end
    pcall(api.messaging.UnregisterReceiver,connectivityMessage,onConnectivityChanged)
    connectivityMessage=nil
end
Probe.OnWorldLoad=function(load)
    if loadRefreshAudit then loadRefreshAudit.CancelBridgeRefresh();loadRefreshAudit=nil end
    startConnectivityCapture()
    editRefreshRemaining,editRefreshDelay,editRefreshAttempt=0,0,0
    waterWorld('load')
    local ok,err=pcall(persistenceLoad,load)
    if not ok then ledgerReset();spans,indices={},{};writeSpans();persistenceLog('load-error',err) end
end
Probe.OnWorldActivation=function()
    startConnectivityCapture()
    waterWorld('activate') -- New parks may never emit OnWorldLoad.
    local ok,err=pcall(persistenceActivate)
    if not ok then persistenceLog('activation-error',err) end
end
Probe.OnWorldDeactivation=function()
    if cornerOwner and cornerOwner.clearCamera then cornerOwner.clearCamera() end
    if loadRefreshAudit then loadRefreshAudit.CancelBridgeRefresh();loadRefreshAudit=nil end
    stopConnectivityCapture()
    pendingReplacementNeighbours=nil;handoffAudit=nil
    editRefreshRemaining,editRefreshDelay,editRefreshAttempt=0,0,0
    Probe.junctionAudit=nil
    waterWorld('deactivate')
    persistencePending,persistenceOwner=nil,nil
    persistenceAuditRecords,persistenceAuditOwner={},nil
end


local fpPlacementRemaining=48
local function fpPlacementElement(mode,civil,id,event)
    if fpPlacementRemaining<=0 or not id or not civil or civil:IsConnection(id)~=true then return end
    local selected=mode and mode:GetElement()
    local _,element,width=civil:GetConnectionNetworkElementWidth(id)
    if not (isDedicatedBridge(selected) or isDedicatedBridge(element)) then return end
    local a,b=civil:GetConnectionJunctions(id)
    if not a or not b then return end
    local p=api.transform.CalculateWorldTransform(a):GetPos()
    local q=api.transform.CalculateWorldTransform(b):GetPos()
    fpPlacementRemaining=fpPlacementRemaining-1
    api.debug.AddCrashAnnotationString('FloatingPathsGyroRoutes/v1',string.format(
        'BRIDGE PLACEMENT %s id=%s selected=%s actual=%s width=%s A=%.3f,%.3f,%.3f B=%.3f,%.3f,%.3f',
        event,tostring(id),tostring(selected),tostring(element),tostring(width),
        p:GetX(),p:GetY(),p:GetZ(),q:GetX(),q:GetY(),q:GetZ()))
end
local function capture(self, startEntity, connection, endEntity)
    pcall(fpPlacementElement,self.buildingMode,self.CivilEngAPI,connection,'confirm')
    local mode = self.buildingMode
    if not mode or not isBridgeTarget(mode:GetElement()) or not mode:IsStraightLineMode() then return end
    if not startEntity or not connection or not endEntity then return end
    local a = api.transform.CalculateWorldTransform(startEntity):GetPos()
    local b = api.transform.CalculateWorldTransform(endEntity):GetPos()
    local dx, dz = b:GetX() - a:GetX(), b:GetZ() - a:GetZ()
    if dx * dx + dz * dz < 1 then return end
    local width = tonumber(mode:GetWidth())
    if not width or width <= 0 then return end
    local expected=bridgeWidths[mode:GetElement()]
    if expected and math.abs(width-expected)>.02 then return end
    local halfWidth = math.min(width * 0.5, 20)
    local line = string.format("S %.6f %.6f %.6f %.6f %.6f %.6f %.6f",
        a:GetX(), a:GetY(), a:GetZ(), b:GetX(), b:GetY(), b:GetZ(), halfWidth)
    local written, reason = ledgerStage(mode, self.CivilEngAPI, connection, line, mode:GetElement())
    if not written then
        api.debug.Trace("FP24: cannot send guest-height spans: " .. tostring(reason))
    elseif placementDiagnostics then
        api.debug.Trace("FP28: staged straight guest span " .. tostring(connection))
    end
end
-- Read-only observers. Original API calls remain outside pcall so errors and
-- coroutine yields propagate normally. Diagnostic failures are contained.
local auditMode, auditCount = nil, 0
local auditSeen, auditBudgets = {}, {}
-- ReplaceConnection does not call PathRampHelper.ConfirmPathRamp. Observe its
-- existing replacement requests and publish once the completed preview exists.
-- No polling, world enumeration, or new native memory checks are needed.
local replacementCollectors=global.setmetatable({}, {__mode='k'})
local replacementWrapped=global.setmetatable({}, {__mode='k'})
local function replacementSources(ids,civileng)
    local sources,keys={},{}
    if #committed==0 then return sources,keys end
    for _,id in global.ipairs(ids) do
        local key=tostring(id)
        local found=false
        for _,record in global.ipairs(committed) do
            if record.key==key and not keys[key] then
                sources[#sources+1]={key=key,geometry=persistenceDecodeLine(record.line)}
                keys[key]=true;found=true
            end
        end
        -- Older builds could leave the pre-replacement ID in the ledger.
        -- Recover only a dedicated bridge with exactly matching known endpoint
        -- positions and unambiguous saved heights; never survey arbitrary paths.
        if not found and civileng and type(civileng.GetConnectionNetworkElementWidth)=='function' and
           type(civileng.GetConnectionJunctions)=='function' and civileng:IsConnection(id)==true then
            local _,element=civileng:GetConnectionNetworkElementWidth(id)
            if isDedicatedBridge(element) then
                local a,b=civileng:GetConnectionJunctions(id)
                if a and b then
                    local p=api.transform.CalculateWorldTransform(a):GetPos()
                    local q=api.transform.CalculateWorldTransform(b):GetPos()
                    local matches={}
                    local function close(pos,x,z)local dx,dz=pos:GetX()-x,pos:GetZ()-z;return dx*dx+dz*dz<=.25*.25 end
                    local firstY,lastY,ambiguous
                    for _,record in global.ipairs(committed) do
                        local g=persistenceDecodeLine(record.line)
                        local forward=close(p,g[1],g[3]) and close(q,g[4],g[6])
                        local backward=close(q,g[1],g[3]) and close(p,g[4],g[6])
                        if forward or backward then
                            local py,qy=forward and g[2] or g[5],forward and g[5] or g[2]
                            if firstY and (math.abs(firstY-py)>.02 or math.abs(lastY-qy)>.02) then ambiguous=true end
                            firstY,lastY=py,qy
                            matches[#matches+1]={key=record.key,geometry=g}
                        end
                    end
                    if not ambiguous then
                        for _,source in global.ipairs(matches) do
                            if not keys[source.key] then sources[#sources+1]=source;keys[source.key]=true end
                        end
                    end
                end
            end
        end
    end
    return sources,keys
end
local function replacementPoint(pos,sources)
    local x,z=pos:GetX(),pos:GetZ()
    local height
    for _,source in global.ipairs(sources) do
        local g=source.geometry
        local dx,dz=g[4]-g[1],g[6]-g[3]
        local t=((x-g[1])*dx+(z-g[3])*dz)/(dx*dx+dz*dz)
        local clamped=math.max(0,math.min(1,t))
        local ex,ez=x-g[1]-clamped*dx,z-g[3]-clamped*dz
        if ex*ex+ez*ez<=.25*.25 then
            local y=g[2]+clamped*(g[5]-g[2])
            if height and math.abs(height-y)>.02 then return nil end
            height=y
        end
    end
    return height
end
local function replacementRecord(civileng,id,sources)
    if civileng:IsConnection(id)~=true then return nil end
    local _,element,width=civileng:GetConnectionNetworkElementWidth(id)
    local expected=bridgeWidths[element]
    if not expected or type(width)~='number' or math.abs(width-expected)>.02 then return nil end
    local a,b=civileng:GetConnectionJunctions(id)
    if not a or not b then return nil end
    local p=api.transform.CalculateWorldTransform(a):GetPos()
    local q=api.transform.CalculateWorldTransform(b):GetPos()
    -- Only recorded straight bridge geometry is transferred. Do not invent
    -- bank heights for unrelated/curved stock paths during a brush replacement.
    local py,qy=replacementPoint(p,sources),replacementPoint(q,sources)
    if not py or not qy then return nil end
    local g=persistenceGeometry({p:GetX(),py,p:GetZ(),q:GetX(),qy,q:GetZ(),width*.5})
    -- Require a continuous collinear source chain, including matching bank Y.
    -- Endpoint-only matching could accidentally span a gap or cut a corner.
    local intervals={}
    local dx,dz=g[4]-g[1],g[6]-g[3]
    local length2=dx*dx+dz*dz
    for _,source in global.ipairs(sources) do
        local s=source.geometry
        local a=((s[1]-g[1])*dx+(s[3]-g[3])*dz)/length2
        local b=((s[4]-g[1])*dx+(s[6]-g[3])*dz)/length2
        local ex,ez=s[1]-g[1]-a*dx,s[3]-g[3]-a*dz
        local fx,fz=s[4]-g[1]-b*dx,s[6]-g[3]-b*dz
        if ex*ex+ez*ez<=.25*.25 and fx*fx+fz*fz<=.25*.25 and
           math.abs(s[2]-(py+a*(qy-py)))<=.02 and math.abs(s[5]-(py+b*(qy-py)))<=.02 then
            intervals[#intervals+1]={math.min(a,b),math.max(a,b)}
        end
    end
    table.sort(intervals,function(a,b)return a[1]<b[1] end)
    local covered=0
    for _,interval in global.ipairs(intervals) do
        if interval[1]>covered+.0001 then return nil end
        covered=math.max(covered,interval[2])
        if covered>=.9999 then break end
    end
    if covered<.9999 then return nil end
    return {entity=id,line=persistenceLine(g),element=element,civileng=civileng}
end

-- A replacement can recreate the selected connection's junction and its
-- neighbouring connections. The native result lists only the selected IDs.
local function replacementNeighbours(civil,ids,selected)
    local records,found,neighbours={},{},{}
    for _,record in global.ipairs(committed) do records[record.key]=record end
    local function point(junction)
        local p=api.transform.CalculateWorldTransform(junction):GetPos()
        return {p:GetX(),p:GetY(),p:GetZ()}
    end
    local function collect(junction)
        for id in global.pairs(civil:GetJunctionConnections(junction) or {}) do
            local key=tostring(id)
            local record=records[key]
            if record and not selected[key] and not found[key] and civil:IsConnection(id)==true then
                local a,b=civil:GetConnectionJunctions(id)
                if a and b then
                    found[key]=true
                    neighbours[#neighbours+1]={key=key,a=point(a),b=point(b),geometry=persistenceDecodeLine(record.line)}
                end
            end
        end
    end
    for _,id in global.ipairs(ids) do
        if selected[tostring(id)] and civil:IsConnection(id)==true then
            local a,b=civil:GetConnectionJunctions(id)
            if a and b then collect(a);collect(b) end
        end
    end
    return neighbours
end
local function stageReplacementNeighbours(request,id,seen,records)
    local civil=request.civileng
    if not request.neighbours or #request.neighbours==0 or civil:IsConnection(id)~=true then return end
    local function matches(pos,old)
        local dx,dy,dz=pos:GetX()-old[1],pos:GetY()-old[2],pos:GetZ()-old[3]
        return dx*dx+dy*dy+dz*dz<=.02*.02
    end
    local function collect(junction)
        for other in global.pairs(civil:GetJunctionConnections(junction) or {}) do
            local key=tostring(other)
            if not seen[key] and civil:IsConnection(other)==true then
                local a,b=civil:GetConnectionJunctions(other)
                if a and b then
                    local p=api.transform.CalculateWorldTransform(a):GetPos()
                    local q=api.transform.CalculateWorldTransform(b):GetPos()
                    local match,count=nil,0
                    for _,source in global.ipairs(request.neighbours) do
                        if (matches(p,source.a) and matches(q,source.b)) or
                           (matches(q,source.a) and matches(p,source.b)) then
                            match=source;count=count+1
                        end
                    end
                    if count==1 and key~=match.key then
                        local record=replacementRecord(civil,other,{match})
                        if record then
                            record.previousKey=match.key;seen[key]=true;records[#records+1]=record
                        end
                    end
                end
            end
        end
    end
    local a,b=civil:GetConnectionJunctions(id)
    if a and b then collect(a);collect(b) end
end
recoverReplacementNeighbours=function()
    if replacementEdits then return end
    -- Resolve the final IDs again. The editor may expose them only after
    -- commit, and a neighbouring segment may have acquired a new ID too.
    local byKey,seen,covered,selected={},{},{},{}
    local function accept(record)
        local key=tostring(record.entity)
        record.key=key
        if ledgerProbe(record,true)~=true or not ledgerRestorable(record) then return false end
        record.verified=true
        byKey[key]=record;seen[key]=true;covered[key]=true
        if record.previousKey then covered[record.previousKey]=true end
        return true
    end
    for _,record in global.ipairs(committed) do
        local live=ledgerProbe(record,true)
        if live==nil then handoffNote('waiting live API');return end
        if live then
            byKey[record.key]=record;seen[record.key]=true
            if ledgerRestorable(record) then
                covered[record.key]=true
                if record.previousKey then covered[record.previousKey]=true end
            end
        end
    end
    local batch=pendingReplacementNeighbours
    for index,request in global.ipairs(batch) do
        for key in global.pairs(request.oldKeys) do selected[key]=index end
    end
    for index,request in global.ipairs(batch) do
        local c=ledgerLiveAPI(request)
        if not c or #request.newIDs==0 then handoffNote('waiting IDs');return end
        request.civileng=c
        for _,id in global.ipairs(request.newIDs) do
            local key=tostring(id)
            if c:IsConnection(id)~=true then
                if not selected[key] or selected[key]<=index then handoffNote('waiting connection '..key);return end
            else
                local _,element=c:GetConnectionNetworkElementWidth(id)
                if not element then handoffNote('waiting style '..key);return end
                if isDedicatedBridge(element) then
                    local r=replacementRecord(c,id,request.sources)
                    if not r or not accept(r) then handoffNote('waiting endpoints '..key);return end
                else
                    byKey[key]=nil
                end
                local fresh={}
                stageReplacementNeighbours(request,id,seen,fresh)
                for _,record in global.ipairs(fresh) do
                    if not accept(record) then handoffNote('waiting neighbour');return end
                end
            end
        end
    end
    for _,request in global.ipairs(batch) do
        for _,old in global.ipairs(request.neighbours or {}) do
            if not selected[old.key] and not covered[old.key] then
                handoffNote('waiting neighbour '..old.key);return
            end
        end
    end
    local result={}
    for _,record in global.ipairs(committed) do
        if byKey[record.key] then
            result[#result+1]=byKey[record.key];byKey[record.key]=nil
        end
    end
    for _,record in global.pairs(byKey) do result[#result+1]=record end
    if #result>128 then handoffNote('capacity');return end
    committed=result;pendingReplacementNeighbours=nil
end
local function stageReplacement(mode)
    local active=mode.tActiveData
    local edit=active and active._fp69ReplacementEdits
    if not edit then return end
    replacementEdits=edit
    for _,record in global.ipairs(edit.records) do
        local ok,why=ledgerStage(mode,record.civileng,record.entity,record.line,record.element)
        if not ok then ledgerLog('replacement-stage-failed',tostring(why)) end
    end
end
local function finishReplacementPreview(mode,batch,previous)
    local active=mode.tActiveData
    local transaction=active and (active.changeListHierarchy or active)
    if previous and previous~=transaction then ledgerFinish(previous,false,true) end
    if not transaction or not active.undoPreview or not batch or #batch==0 then return end
    local edit={transaction=transaction,oldKeys={},records={}}
    local seen={}
    for _,request in global.ipairs(batch) do
        for key in global.pairs(request.oldKeys) do edit.oldKeys[key]=true end
        for _,id in global.ipairs(request.newIDs) do
            local key=tostring(id)
            if not seen[key] then
                seen[key]=true
                pcall(fpPlacementElement,mode,request.civileng,id,'replacement')
                local record=replacementRecord(request.civileng,id,request.sources)
                if record then edit.records[#edit.records+1]=record end
            end
        end
    end
    for _,request in global.ipairs(batch) do
        for _,id in global.ipairs(request.newIDs) do
            stageReplacementNeighbours(request,id,seen,edit.records)
        end
    end
    edit.neighbourBatch=batch
    active._fp69ReplacementEdits=edit
    stageReplacement(mode)
    ledgerLog('replacement-preview','recorded='..tostring(#edit.records))
end
local function installReplacementRecorder(mode)
    for _,name in global.ipairs({'CreateReplacementEntity','CreateReplacementEntities'}) do
        local original=mode[name]
        if type(original)=='function' and not replacementWrapped[original] then
            local wrapper=function(self,ids,...)
                local batch=replacementCollectors[self]
                local sources,keys,neighbours
                if batch then
                    local ok,a,b=pcall(replacementSources,name=='CreateReplacementEntity' and {ids} or (ids or {}),self.api and self.api.civileng)
                    if ok then
                        sources,keys=a,b
                        if #sources>0 then
                            local captured,value=pcall(replacementNeighbours,self.api.civileng,
                                name=='CreateReplacementEntity' and {ids} or (ids or {}),keys)
                            if captured then neighbours=value end
                        end
                    end
                end
                local result=packResults(original(self,ids,...))
                local returned=name=='CreateReplacementEntity' and {result[1]} or result[1]
                if type(returned)=='table' then
                    for _,id in global.ipairs(returned) do
                        if type(id)=='number' and id>0 then
                            if #repairSeeds>=16 then global.table.remove(repairSeeds,1) end
                            repairSeeds[#repairSeeds+1]=id
                        end
                    end
                end
                if sources and #sources>0 and self.api and self.api.civileng then
                    batch[#batch+1]={sources=sources,oldKeys=keys,civileng=self.api.civileng,neighbours=neighbours,
                        newIDs=name=='CreateReplacementEntity' and {result[1]} or (result[1] or {})}
                end
                return unpackResults(result,1,result.n)
            end
            replacementWrapped[wrapper]=true;mode[name]=wrapper
        end
    end
    local original=mode._BeginPreview
    if type(original)=='function' and not replacementWrapped[original] then
        local wrapper=function(self,...)
            local previous=self.tActiveData and (self.tActiveData.changeListHierarchy or self.tActiveData)
            local batch={};replacementCollectors[self]=batch
            local result=packResults(original(self,...)) -- Preserve stock errors/yields.
            replacementCollectors[self]=nil
            ledgerCall(finishReplacementPreview,self,batch,previous)
            return unpackResults(result,1,result.n)
        end
        replacementWrapped[wrapper]=true;mode._BeginPreview=wrapper
    end
end
local function auditState()
    local f = api.freebuild
    if not f then return 'freebuild=absent' end
    return 'freebuild=' .. tostring(f.bFreeBuildEnabled) ..
        ' networkSnap=' .. tostring(f.bNetworkSnapEnabled) ..
        ' buildingSnap=' .. tostring(f.bBuildingSnapEnabled) ..
        ' networkAlign=' .. tostring(f.bNetworkAlignEnabled)
end
-- Preview objects are replaced while the cursor moves. Deduplicate by semantic
-- result, not object identity; keep identity in output for correlation only.
-- Each Freebuild state owns a separate budget, including reserved commit slots.
local function auditSend(event, detail, preview)
    if not placementDiagnostics then return end
    local f = api.freebuild
    local state = not f and 'absent' or (f.bFreeBuildEnabled == true and 'on' or 'off')
    local critical = event == 'attempt' or string.sub(event, 1, 9) == 'workflow.' or
        string.find(event, 'commit-call', 1, true) ~= nil
    local bucket = state .. (critical and '-commit' or '-poll')
    local limit = critical and 32 or 128
    local used = auditBudgets[bucket] or 0
    if used >= limit then return end
    local value = event .. ' ' .. auditState() .. ' ' .. detail
    if not critical and auditSeen[value] then return end
    auditSeen[value] = true
    auditBudgets[bucket] = used + 1
    auditCount = auditCount + 1
    api.debug.AddCrashAnnotationString('FloatingPathsPlacementAudit/v1',
        tostring(auditCount) .. ' ' .. string.sub(value .. ' preview=' .. tostring(preview), 1, 1900))
end
local function auditSelected(preview)
    return auditMode and auditMode.tActiveData and
        auditMode.tActiveData.undoPreview == preview and
        isBridgeTarget(auditMode:GetElement()) and auditMode:IsStraightLineMode()
end
local function auditResult(stage, name, result, preview)
    if not placementDiagnostics then return end
    local detail = 'returns=' .. tostring(result.n)
    for i = 1, result.n do
        local v = result[i]
        if type(v) == 'table' then
            local keys, count = {}, 0
            for key, value in global.pairs(v) do
                count = count + 1
                if type(key) == 'string' and type(value) == 'boolean' and value and #keys < 80 then
                    keys[#keys + 1] = string.sub(key, 1, 80)
                end
            end
            table.sort(keys)
            detail = detail .. ' r' .. tostring(i) .. '=table(' .. tostring(count) .. ') true=[' .. table.concat(keys, ',') .. ']'
        elseif type(v) == 'boolean' or type(v) == 'nil' or type(v) == 'number' then
            detail = detail .. ' r' .. tostring(i) .. '=' .. tostring(v)
        else
            detail = detail .. ' r' .. tostring(i) .. '=' .. type(v)
        end
    end
    auditSend(stage .. '.' .. name, detail, preview)
end
-- Permit only the observed construction failure for the selected ordinary path.
-- Capture the unmodified reason query before our audit wrappers are installed.
local trialReasonQuery
local function trialEligible(reasons, decision)
    if decision ~= false or type(reasons) ~= 'table' or reasons.bTerrainTooSteep ~= true then return false end
    for key, value in global.pairs(reasons) do
        if key ~= 'bTerrainTooSteep' and value ~= false and value ~= nil then return false end
    end
    return true
end
local function trialAdjust(name, result, ...)
    if not auditSelected(...) then return end
    local f = api.freebuild
    if f and f.bFreeBuildEnabled then return end
    if name == 'GetCommitFailReasons' then
        if not trialEligible(result[1], result[2]) then return end
        local copy = {}
        for key, value in global.pairs(result[1]) do copy[key] = value end
        copy.bTerrainTooSteep = false
        result[1], result[2] = copy, true
    elseif name == 'CanCommitPreview' or name == 'CanCommitPreviewApprox' then
        if result[1] ~= false or type(trialReasonQuery) ~= 'function' then return end
        local reasons, decision = trialReasonQuery(...)
        if not auditSelected(...) or (api.freebuild and api.freebuild.bFreeBuildEnabled) then return end
        if not trialEligible(reasons, decision) then return end
        result[1] = true
    else
        return
    end
    pcall(auditSend, 'trial.steep-only-bypass', name, ...)
end

local afterUndoCommit
local auditWrapped = {}
local function auditWrap(owner, name, stage)
    if not owner or type(owner[name]) ~= 'function' or auditWrapped[owner[name]] then return end
    local original = owner[name]
    local wrapper = function(...)
        local ok, selected = pcall(auditSelected, ...)
        if name~='CommitPreview' and not placementDiagnostics and (not ok or not selected) then return original(...) end
        local result=packResults(original(...))
        if name=='CommitPreview' then
            pcall(completedNetworkEdit,result,...)
            if placementDiagnostics and afterUndoCommit then pcall(afterUndoCommit,result,...) end
        end
        if placementDiagnostics then pcall(auditResult,stage,name,result,...) end
        if ok and selected then pcall(trialAdjust,name,result,...) end
        return unpackResults(result,1,result.n)
    end
    auditWrapped[wrapper] = true
    owner[name] = wrapper
end
local auditedAPINames={'GetCommitFailReasons','CanCommitPreview','CanCommitPreviewApprox'}
local function auditInstallAPIs()
    local f = api.freebuild
    local native = f and f.og and f.og.undo
    -- World changes may replace Undo API entries as well as mode instances.
    -- Capture the current unwrapped reason provider before installing wrappers.
    local reason = (native and native.GetCommitFailReasons) or (api.undo and api.undo.GetCommitFailReasons)
    if type(reason) == 'function' and not auditWrapped[reason] then trialReasonQuery = reason end
    for _, name in global.ipairs(auditedAPINames) do
        if native then auditWrap(native, name, 'original') end
        auditWrap(api.undo, name, native and 'effective' or 'native-effective')
    end
    auditWrap(api.undo, 'CommitPreview', 'effective')
end
local hookSeen, hookCount = {}, 0
local function hookLog(event, detail)
    if not placementDiagnostics then return end
    local key=event..' '..tostring(detail)
    if hookCount>=96 or hookSeen[key] then return end
    hookCount=hookCount+1;hookSeen[key]=true
    if api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
        pcall(api.debug.AddCrashAnnotationString,'FloatingPathsPlacementAudit/v1','FP34 hook '..string.sub(key,1,1800))
    end
end

local function bindPreviewContext(self)
    auditMode = self
    auditInstallAPIs()
    if not placementDiagnostics then return end
    local element, straight = self:GetElement(), self:IsStraightLineMode()
    local width = type(self.GetWidth) == 'function' and self:GetWidth() or 'unavailable'
    auditSend('scope.preview', 'element=' .. tostring(element) .. ' straight=' .. tostring(straight) .. ' width=' .. tostring(width),
        self.tActiveData and self.tActiveData.undoPreview)
end

-- This first dedicated bridge type supports straight spans only. Override the
-- query used by the actual geometry helpers, rather than merely labelling a
-- curved connection as a straight span. Preserve the user's curved-path setting.
local bridgeStraightQueries=global.setmetatable({}, {__mode='k'})
local function installBridgeStraightQuery(mode)
    local original=mode.IsStraightLineMode
    if type(original)~='function' or bridgeStraightQueries[original] then return end
    local wrapper=function(self,...)
        if type(self.GetElement)=='function' and isDedicatedBridge(self:GetElement()) then return true end
        return original(self,...)
    end
    bridgeStraightQueries[wrapper]=true
    mode.IsStraightLineMode=wrapper
end
local function setupPlacementAudit(providedMode, instance)
    local mode = providedMode or require('Editors.Building.BuildingMode')
    installBridgeStraightQuery(mode)
    installReplacementRecorder(mode)
    hookLog(instance and 'mode-instance' or 'mode-module', 'Run='..type(mode.Run)..' Try='..type(mode._TryCommitPreview)..' Outlines='..type(mode._UpdateInstanceOutlines))
    if instance then
        if global.rawget(mode,'_fp34InstanceBound') then return end
        mode._fp34InstanceBound=true
    else
        if mode._fp29AuditInstalled then return end
        mode._fp29AuditInstalled=true
    end
    local refreshCursor=mode._UpdateCursor
    if type(refreshCursor)=='function' then
        mode._UpdateCursor=function(self,...)
            cornerTick("cursor")
            return refreshCursor(self,...)
        end
    end
    local outlines = mode._UpdateInstanceOutlines
    if type(outlines) == 'function' then
        mode._UpdateInstanceOutlines = function(self, ...)
            -- This runs on preview updates before a user can reach commit.
            local ok,err=pcall(bindPreviewContext,self)
            if not ok then hookLog('outline-bind-error',err) end
            return outlines(self, ...)
        end
    end
    local run, attempt = mode.Run, mode._TryCommitPreview
    mode.Run = function(self, ...)
        auditMode = self
        pcall(auditInstallAPIs)
        return run(self, ...)
    end
    mode._TryCommitPreview = function(self, ...)
        auditMode = self
        pcall(auditInstallAPIs)
        local ok, selected = pcall(auditSelected, self.tActiveData and self.tActiveData.undoPreview)
        if placementDiagnostics and ok and selected then
            pcall(auditSend, 'attempt', '', self.tActiveData.undoPreview)
        end
        local transaction = self.tActiveData and (self.tActiveData.changeListHierarchy or self.tActiveData)
        ledgerCall(stageReplacement,self)
        -- Keep the currently published bridge support through native commit.
        -- Reconcile and publish the completed edit afterwards.
        local result = packResults(attempt(self, ...))
        ledgerCall(ledgerFinish, transaction, result[1] == true)
        if result[1]==true then
            if not pendingReplacementNeighbours and not handoffAudit and repairDelay==0 then publishCorners(committed,'commit') end
            cornerDelay=1
        end
        if placementDiagnostics and ok and selected then pcall(auditResult, 'workflow', 'TryCommitPreview', result, 'see-attempt') end
        return unpackResults(result, 1, result.n)
    end
    local cancel = mode._CancelPreview
    if type(cancel) == 'function' then
        mode._CancelPreview = function(self, ...)
            local transaction = self.tActiveData and (self.tActiveData.changeListHierarchy or self.tActiveData)
            local result = packResults(cancel(self, ...))
            ledgerCall(ledgerFinish, transaction, false, true)
            return unpackResults(result, 1, result.n)
        end
    end
    pcall(auditInstallAPIs)
end

local function bindActualPathHelper(self, phase)
    if placementDiagnostics then hookLog('helper-entry', phase..' mode='..type(self.buildingMode)) end
    if not self.buildingMode then return end
    if not global.rawget(self.buildingMode,'_fp34InstanceBound') or not bridgeStraightQueries[self.buildingMode.IsStraightLineMode] then setupPlacementAudit(self.buildingMode,true) end
    bindPreviewContext(self.buildingMode)
end
local function installPathHelper(helper)
    hookLog('helper-module','Init='..type(helper.Init)..' Advance='..type(helper.Advance)..' Ramp='..type(helper.AdvancePathRamp)..' Confirm='..type(helper.ConfirmPathRamp))
    if not helper._fp34BindingsInstalled then
        helper._fp34BindingsInstalled=true
        for _,name in global.ipairs({'Init','Advance','AdvancePathRamp'}) do
            local original=helper[name]
            if type(original)=='function' then
                helper[name]=function(self,...)
                    if name=='Init' then
                        local result=packResults(original(self,...))
                        local ok,err=pcall(bindActualPathHelper,self,name)
                        if not ok then hookLog('helper-bind-error',name..' '..tostring(err)) end
                        ledgerCall(ledgerBeforeBuild,true)
                        local auditOK,audit=pcall(require,'FloatingPaths.NavigationAudit')
                        if auditOK and type(audit.Refresh)=='function' then pcall(audit.Refresh,committed,api) end
                        return unpackResults(result,1,result.n)
                    end
                    local ok,err=pcall(bindActualPathHelper,self,name)
                    if not ok then hookLog('helper-bind-error',name..' '..tostring(err)) end
                    local result=packResults(original(self,...))
                    cornerTick("tool")
                    local auditOK,audit=pcall(require,'FloatingPaths.NavigationAudit')
                    if auditOK and type(audit.RetryDue)=='function' then
                        local retryOK,due=pcall(audit.RetryDue)
                        if retryOK and due then ledgerCall(ledgerReconcile,true);ledgerCall(ledgerPublish,true) end
                    end
                    return unpackResults(result,1,result.n)
                end
            end
        end
    end
    if not helper._fp10OriginalConfirm then
        local original = helper.ConfirmPathRamp
        helper._fp10OriginalConfirm = original
        helper.ConfirmPathRamp = function(self, startEntity, connection, endEntity)
            original(self, startEntity, connection, endEntity)
            local ok, err = pcall(capture, self, startEntity, connection, endEntity)
            if not ok then api.debug.Trace("FP10 span capture: " .. tostring(err)) end
        end
    end
end
local installWaterMode
Probe.AddLuaHooks=function(add)
    add('Editors.Building.BuildJunctionAndConnection',function(helper)
        local ok,tool=pcall(require,'FloatingPaths.BridgeTool')
        if ok then tool.HookBridgeHeightHelper(helper) end
    end)
    add('Components.RangerTeamPatrolAutomator',function(base)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HybridPatrolHook(base,api)end
    end)
    add('Components.MaintenanceTeamPatrolAutomator',function(base)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HybridPatrolHook(base,api)end
    end)
    add('VehicleTasks.ScanDinosaur',function(base)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HybridTaskReportHook(base,api,1)end
    end)
    add('VehicleTasks.MedicateDinosaur',function(base)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HybridTaskReportHook(base,api,2)end
    end)
    add('VehicleTasks.ReturnToSpawnPoint',function(base)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HybridTaskReportHook(base,api,3)end
    end)
    add('VehicleTasks.BaseVisitFoundation',function(base)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HybridFoundationHook(base,api,function()return committed end)end
    end)
    add('Editors.Vehicle.DriveVehicleUIMode',function(mode)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HookDrivingMode(mode) end
    end)
    add('Editors.Vehicle.SelectVehicleDestinationUIMode',function(mode)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HookTaskMode(mode,function()return committed end) end
    end)
    add('Editors.Vehicle.InspectVehicleUIMode',function(mode)
        local ok,diagnostic=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if ok then diagnostic.HookInspectMode(mode) end
    end)
    add('Editors.Building.CopyPathStyleFromExistingConnection',function(helper)
        local ok,tool=pcall(require,'FloatingPaths.BridgeTool')
        if ok then tool.HookPathPicker(helper)else hookLog('bridge-picker-error',tool)end
    end)
    add('Windows.MainHUD',function(hud)
        installNetworkHUD(hud)
        local ok,tool=pcall(require,'FloatingPaths.BridgeTool')
        if ok then tool.HookHUD(hud)else hookLog('bridge-ui-error',tool)end
    end)
    add('Editors.Building.BuildingMode',function(mode)
        local ok,tool=pcall(require,'FloatingPaths.BridgeTool')
        if ok then tool.HookBuildingMode(mode)else hookLog('bridge-mode-error',tool)end
        local hybridOK,hybrid=pcall(require,'FloatingPaths.AnchorDiagnostic')
        if hybridOK then hybrid.HybridBuildingHook(mode,api,function()return committed end)end
        hookLog('require','BuildingMode')
        local ok,err=pcall(setupPlacementAudit,mode,false)
        if not ok then hookLog('mode-install-error',err) end
    end)
    add('Editors.Terrain.TerrainEditMode',function(mode)
        local ok,err=pcall(installWaterMode,mode)
        if not ok then hookLog('water-install-error',err) end
    end)
    add('Helpers.PathRampHelper',function(helper)
        hookLog('require','PathRampHelper')
        local ok,err=pcall(installPathHelper,helper)
        if not ok then hookLog('helper-install-error',err) end
        local toolOK,tool=pcall(require,'FloatingPaths.BridgeTool')
        if toolOK then tool.HookPathHelper(helper)end
    end)
end

local waterMode, waterCaptured = nil, {}
local natureCaptured = {}
local function armSourceSurvey(label)
    if not placementDiagnostics then return end
    if #committed==0 then return false end
    local xmin,xmax,zmin,zmax=math.huge,-math.huge,math.huge,-math.huge
    for _,record in global.ipairs(committed) do
        local g=persistenceDecodeLine(record.line)
        local margin=g[7]+4.75
        xmin=math.min(xmin,g[1]-margin,g[4]-margin)
        xmax=math.max(xmax,g[1]+margin,g[4]+margin)
        zmin=math.min(zmin,g[3]-margin,g[6]-margin)
        zmax=math.max(zmax,g[3]+margin,g[6]+margin)
    end
    -- A compact read-only diagnostic window. Keep the native12-attempt process
    -- limit; no source/cost/span data is modified by a survey request.
    if xmax-xmin>512 or zmax-zmin>512 or
       (math.ceil(xmax)-math.floor(xmin))*(math.ceil(zmax)-math.floor(zmin))>8192 then
        hookLog('water-survey-declined','bounds exceed compact diagnostic limit')
        return false
    end
    local payload=string.format('FP30 %.6f %.6f %.6f %.6f\n',xmin,xmax,zmin,zmax)
    api.debug.AddCrashAnnotationString('FloatingPathsPlacementAudit/v1',
        'FP62 terrain survey-request stage='..tostring(label)..' spans='..tostring(#committed)..' '..payload)
    api.debug.AddCrashAnnotationString('FloatingPathsSourceSurvey/v1',payload)
    return true
end
local function bindWaterMode(self)
    waterMode=self
    auditInstallAPIs()
end
installWaterMode=function(mode)
    if global.rawget(mode,'_fp36WaterBound') then return end
    local attempt=mode.TryCommitTerrainPreviews
    if type(attempt)~='function' then error('TerrainEditMode.TryCommitTerrainPreviews unavailable') end
    mode._fp36WaterBound=true
    mode.TryCommitTerrainPreviews=function(self,...)
        local ok,err=pcall(bindWaterMode,self)
        if not ok then hookLog('water-bind-error',err) end
        return attempt(self,...)
    end
    local init=mode.Init
    if type(init)=='function' then
        mode.Init=function(self,...)
            local result=packResults(init(self,...))
            local ok,err=pcall(installWaterMode,self)
            if not ok then hookLog('water-instance-error',err) end
            return unpackResults(result,1,result.n)
        end
    end
    hookLog('water-hook','terrain commit entry bound')
end
local waterNames={[0]='shallow',[1]='deep',[2]='remove'}
-- Audited stock TerrainEditMode: nature=0,water=1. Nature tool indices are
-- dynamic; use the live tool-name map rather than assigning brush numbers.
local function natureStage(mode)
    local config=mode.tConfig
    local selected=type(config.tSelectedTool)=='table' and config.tSelectedTool.nature
    local names=mode.tToolNameToIndex
    if type(selected)~='number' or selected~=math.floor(selected) or selected<0 or selected>65535 or type(names)~='table' then return end
    local stage=selected==names.removenature and 'erase' or 'paint'
    if natureCaptured[stage] then return end
    local name,count=nil,0
    for key,index in global.pairs(names) do
        count=count+1
        if count>512 then return end
        if index==selected and type(key)=='string' then name=key;break end
    end
    if not name then return end
    -- Labels describe a returned edit call,not an atomic completed update.
    return stage,'commit-returned-nature-'..stage..' tool='..string.sub(name,1,96)..' index='..tostring(selected)
end
afterUndoCommit=function(result,preview)
    if not placementDiagnostics then return end
    local mode=waterMode
    if not mode or not mode.tConfig or
       mode.undoPreviewToken~=preview or preview==nil or result[1]==false then return end
    if mode.tConfig.nModeIndex==0 then
        local stage,label=natureStage(mode)
        if stage and armSourceSurvey(label) then natureCaptured[stage]=true end
        return
    end
    if mode.tConfig.nModeIndex~=1 then return end
    local index=mode.tConfig.nWaterIndex
    if not waterNames[index] or waterCaptured[index] then return end
    -- A completed API CALL is not an atomic engine-update snapshot. Captures
    -- follow via the existing post-cost callback, separated by ten seconds.
    if armSourceSurvey('commit-returned-'..waterNames[index]) then waterCaptured[index]=true end
end
local activation=Probe.OnWorldActivation
Probe.OnWorldActivation=function(...)
    pcall(function()
        local diagnostic=require('FloatingPaths.AnchorDiagnostic')
        diagnostic.HybridFoundationHook(require('VehicleTasks.BaseVisitFoundation'),api,function()return committed end)
        diagnostic.HybridPatrolHook(require('Components.RangerTeamPatrolAutomator'),api)
        diagnostic.HybridPatrolHook(require('Components.MaintenanceTeamPatrolAutomator'),api)
        for kind,name in ipairs({'ScanDinosaur','MedicateDinosaur','ReturnToSpawnPoint'})do
            pcall(function()diagnostic.HybridTaskReportHook(require('VehicleTasks.'..name),api,kind)end)
        end
    end)
    pcall(function()
        hybridDeckTick=nil;hybridRetryRemaining=0
        local hud=require('Windows.MainHUD');installNetworkHUD(hud)
        local script=api.world.GetScript(api.world.GetActive())
        if script and script.mainHUD then installNetworkHUD(script.mainHUD)end
    end)
    pcall(auditInstallAPIs)
    installBridgeCatalog('world-activation')
    local bound,why=pcall(function()
        local tool=require('FloatingPaths.BridgeTool')
        local hud=require('Windows.MainHUD');installNetworkHUD(hud);tool.HookHUD(hud)
        tool.HookBuildingMode(require('Editors.Building.BuildingMode'))
        require('FloatingPaths.AnchorDiagnostic').HybridBuildingHook(require('Editors.Building.BuildingMode'),api,function()return committed end)
        tool.HookPathHelper(require('Helpers.PathRampHelper'))
        tool.HookPathPicker(require('Editors.Building.CopyPathStyleFromExistingConnection'))
        local script=api.world.GetScript(api.world.GetActive())
        if script and script.mainHUD then installNetworkHUD(script.mainHUD);tool.AttachHUD(script.mainHUD)end
    end)
    if not bound then hookLog('bridge-activation-error',why)end
    local result=packResults(activation(...))
    local ok,err=pcall(armSourceSurvey,'activation-baseline')
    if not ok then hookLog('water-survey-error',err) end
    return unpackResults(result,1,result.n)
end

Probe.AddContentToCall = function(content)
    if api.acse then table.insert(content, Probe) end
end
local preparedNativeHelper
Probe.Setup = function()
    local lifecycleOK,lifecycle=pcall(require,'FloatingPaths.LifecycleSafety')
    if lifecycleOK and type(lifecycle)=='table' then lifecycle.Install(require('Database.Main'),global.coroutine)end
    local nativeHelperStatus='folder guest helper unavailable'
    local nativeHelperOK,nativeHelper=pcall(require,'FloatingPaths.NativeHelper')
    if nativeHelperOK and type(nativeHelper)=='table' and type(nativeHelper.Prepare)=='function' then
        local hooked,result=pcall(function()
            return nativeHelper.Prepare(api.save,require('Database.MainLevelTransitions'),api.world,function(status)
                -- Working Bridges 1.0 uses the native helper notice for status.
            end,api.game)
        end)
        nativeHelperStatus=hooked and result or 'pre-load helper hooks failed'
        if hooked then
            preparedNativeHelper=nativeHelper
            local ok,manager=pcall(require,'Managers.NotificationManager')
            local priorityOK,prompt=pcall(require,'Interfaces.IPromptStack')
            if ok and priorityOK and type(nativeHelper.InstallNotice)=='function' then
                pcall(nativeHelper.InstallNotice,manager,prompt.Priority_Gameplay,api.time)
            end
        end
    end
    local hudOK,hud=pcall(require,'Windows.MainHUD');if hudOK then installNetworkHUD(hud)end
    installBridgeCatalog('database-setup')
    spans, indices = {}, {}
    ledgerReset()
    local writable, writerError = writeSpans()
    local auditOK, auditError = pcall(setupPlacementAudit)
    if not auditOK then api.debug.Trace("FP25 placement audit unavailable: " .. tostring(auditError)) end
    local terrainOK,terrainError=pcall(function() installWaterMode(require('Editors.Terrain.TerrainEditMode')) end)
    if not terrainOK then hookLog('water-install-error',terrainError) end
    local helperOK,helperError=pcall(installPathHelper,require('Helpers.PathRampHelper'))
    if not helperOK then hookLog('helper-install-error',helperError) end
end
Probe.OnWorldConfigure = function()
    hybridDeckTick=nil;hybridRetryRemaining=0
    pcall(function()require('FloatingPaths.AnchorDiagnostic').HybridDriverReset()end)
    if preparedNativeHelper and type(preparedNativeHelper.Seal)=='function' then pcall(preparedNativeHelper.Seal)end
    local ok,tool=pcall(require,'FloatingPaths.BridgeTool')
    if ok then tool.Reset()end
    lastPublishedData=nil
    persistenceAuditRecords,persistenceAuditOwner={},nil
    installBridgeCatalog('world-configure')
    waterMode,waterCaptured=nil,{}
    natureCaptured={}
    hookSeen,hookCount={},0
    persistenceNotices=0
    spans, indices = {}, {}
    ledgerReset()
    auditMode, auditCount, auditSeen, auditBudgets = nil, 0, {}, {}
    writeSpans()
end
local fp141Activation=Probe.OnWorldActivation
Probe.OnWorldActivation=function(...)
    if preparedNativeHelper and type(preparedNativeHelper.MenuActivated)=='function' then
        pcall(preparedNativeHelper.MenuActivated)
    end
    return fp141Activation(...)
end
local fp144Deactivation=Probe.OnWorldDeactivation
Probe.OnWorldDeactivation=function(...)
    if preparedNativeHelper then
        pcall(preparedNativeHelper.StopMenuWatch)
        pcall(preparedNativeHelper.ClearNotice)
    end
    return fp144Deactivation(...)
end
return Probe
