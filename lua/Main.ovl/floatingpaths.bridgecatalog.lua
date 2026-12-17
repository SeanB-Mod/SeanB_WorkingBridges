local entries={
{element='PAT_Small_Bridge_Element',name='PAT_Small_Bridge',width=4,inserts={
[=[INSERT INTO Elements ("Element","PowerPerMetre","PowerPriority","StrengthToMakeHole","StrengthPerJunction","VisitorCapacityPerMetre","MinRadiusOfCurvature","SlopeLimitInDegrees","ConstructionTaskId","RepairTaskId","SecurityRating","ParkBoundaryUsage","DLCPack","TiltLimitInDegrees","OverlayColour0","OverlayColour1","KerbColour0","KerbColour1","KerbColour0Link","KerbColour1Link") SELECT 'PAT_Small_Bridge_Element',"PowerPerMetre","PowerPriority","StrengthToMakeHole","StrengthPerJunction","VisitorCapacityPerMetre","MinRadiusOfCurvature","SlopeLimitInDegrees","ConstructionTaskId","RepairTaskId","SecurityRating","ParkBoundaryUsage","DLCPack","TiltLimitInDegrees",'505050',NULL,NULL,NULL,0,1 FROM Elements WHERE "Element"='PAT_Small_Invisible_Element']=],
[=[INSERT INTO InternetworkElementClasses ("Element","Class") SELECT 'PAT_Small_Bridge_Element',"Class" FROM InternetworkElementClasses WHERE "Element"='PAT_Small_Invisible_Element']=],
[=[INSERT INTO UIData ("Name","Network","Element","Width","Label","Description","DisplayOrder","Menu","Image","BrushMenu","BrushImage","BrushDisplayOrder","TechTreeRewardID","SandboxEra","EraDisplayBehaviour","ImageJWDB","AltIconJWDB","IsWalkwayTrack","WalkwayIconFilterMode") SELECT 'PAT_Small_Bridge',"Network",'PAT_Small_Bridge_Element',"Width",'[FloatingPaths_BridgePath_Name]','[FloatingPaths_BridgePath_Description]',"DisplayOrder","Menu","Image",NULL,'img/buildCategories/trims.svg',51,NULL,"SandboxEra","EraDisplayBehaviour","ImageJWDB","AltIconJWDB","IsWalkwayTrack","WalkwayIconFilterMode" FROM UIData WHERE "Name"='PAT_Small_Invisible']=],
}},
{element='PAT_Medium_Bridge_Element',name='PAT_Medium_Bridge',width=6,inserts={
[=[INSERT INTO Elements ("Element","PowerPerMetre","PowerPriority","StrengthToMakeHole","StrengthPerJunction","VisitorCapacityPerMetre","MinRadiusOfCurvature","SlopeLimitInDegrees","ConstructionTaskId","RepairTaskId","SecurityRating","ParkBoundaryUsage","DLCPack","TiltLimitInDegrees","OverlayColour0","OverlayColour1","KerbColour0","KerbColour1","KerbColour0Link","KerbColour1Link") SELECT 'PAT_Medium_Bridge_Element',"PowerPerMetre","PowerPriority","StrengthToMakeHole","StrengthPerJunction","VisitorCapacityPerMetre","MinRadiusOfCurvature","SlopeLimitInDegrees","ConstructionTaskId","RepairTaskId","SecurityRating","ParkBoundaryUsage","DLCPack","TiltLimitInDegrees",'505050',NULL,NULL,NULL,0,1 FROM Elements WHERE "Element"='PAT_Medium_Invisible_Element']=],
[=[INSERT INTO InternetworkElementClasses ("Element","Class") SELECT 'PAT_Medium_Bridge_Element',"Class" FROM InternetworkElementClasses WHERE "Element"='PAT_Medium_Invisible_Element']=],
[=[INSERT INTO UIData ("Name","Network","Element","Width","Label","Description","DisplayOrder","Menu","Image","BrushMenu","BrushImage","BrushDisplayOrder","TechTreeRewardID","SandboxEra","EraDisplayBehaviour","ImageJWDB","AltIconJWDB","IsWalkwayTrack","WalkwayIconFilterMode") SELECT 'PAT_Medium_Bridge',"Network",'PAT_Medium_Bridge_Element',"Width",'[FloatingPaths_BridgePath_Name]','[FloatingPaths_BridgePath_Description]',"DisplayOrder","Menu","Image",NULL,'img/buildCategories/trims.svg',51,NULL,"SandboxEra","EraDisplayBehaviour","ImageJWDB","AltIconJWDB","IsWalkwayTrack","WalkwayIconFilterMode" FROM UIData WHERE "Name"='PAT_Medium_Invisible']=],
}},
{element='PAT_Large_Bridge_Element',name='PAT_Large_Bridge',width=8,inserts={
[=[INSERT INTO Elements ("Element","PowerPerMetre","PowerPriority","StrengthToMakeHole","StrengthPerJunction","VisitorCapacityPerMetre","MinRadiusOfCurvature","SlopeLimitInDegrees","ConstructionTaskId","RepairTaskId","SecurityRating","ParkBoundaryUsage","DLCPack","TiltLimitInDegrees","OverlayColour0","OverlayColour1","KerbColour0","KerbColour1","KerbColour0Link","KerbColour1Link") SELECT 'PAT_Large_Bridge_Element',"PowerPerMetre","PowerPriority","StrengthToMakeHole","StrengthPerJunction","VisitorCapacityPerMetre","MinRadiusOfCurvature","SlopeLimitInDegrees","ConstructionTaskId","RepairTaskId","SecurityRating","ParkBoundaryUsage","DLCPack","TiltLimitInDegrees",'505050',NULL,NULL,NULL,0,1 FROM Elements WHERE "Element"='PAT_Large_Invisible_Element']=],
[=[INSERT INTO InternetworkElementClasses ("Element","Class") SELECT 'PAT_Large_Bridge_Element',"Class" FROM InternetworkElementClasses WHERE "Element"='PAT_Large_Invisible_Element']=],
[=[INSERT INTO UIData ("Name","Network","Element","Width","Label","Description","DisplayOrder","Menu","Image","BrushMenu","BrushImage","BrushDisplayOrder","TechTreeRewardID","SandboxEra","EraDisplayBehaviour","ImageJWDB","AltIconJWDB","IsWalkwayTrack","WalkwayIconFilterMode") SELECT 'PAT_Large_Bridge',"Network",'PAT_Large_Bridge_Element',"Width",'[FloatingPaths_BridgePath_Name]','[FloatingPaths_BridgePath_Description]',"DisplayOrder","Menu","Image",NULL,'img/buildCategories/trims.svg',51,NULL,"SandboxEra","EraDisplayBehaviour","ImageJWDB","AltIconJWDB","IsWalkwayTrack","WalkwayIconFilterMode" FROM UIData WHERE "Name"='PAT_Large_Invisible']=],
}},
}
-- FP62: in-memory path catalog insertion; no stock rows or database files edited.
local global=_G
local api=global.api
local assert,error,pcall,type,ipairs,tostring=global.assert,global.error,global.pcall,global.type,global.ipairs,global.tostring
local M={}

local function notice(text)
    if api.debug and api.debug.AddCrashAnnotationString then
        pcall(api.debug.AddCrashAnnotationString,'FloatingPathsPlacementAudit/v1','FP62 catalog '..tostring(text))
    end
end
local function execute(sql,rows)
    local d=api.database
    local stmt=assert(d.ExecuteSQL('Paths',sql),'named Paths database unavailable (catalogue deferred)')
    assert(d.GetState(stmt)~=d.State_Error,'Paths SQL preparation failed')
    d.BindComplete(stmt);d.Step(stmt)
    assert(d.GetState(stmt)~=d.State_Error,'Paths SQL execution failed')
    if rows then
        local result=assert(d.GetAllResults(stmt,false),'Paths SQL result unavailable')
        assert(d.GetState(stmt)~=d.State_Error,'Paths SQL result failed')
        return result
    end
end
local function counts(e)
    return execute("SELECT (SELECT COUNT(*) FROM Elements WHERE Element='"..e.element.."'),(SELECT COUNT(*) FROM InternetworkElementClasses WHERE Element='"..e.element.."'),(SELECT COUNT(*) FROM UIData WHERE Name='"..e.name.."')",true)[1]
end
local function verify(e)
    local c=counts(e);assert(c and c[1]==1 and c[2]==1 and c[3]==1,'bridge catalog row counts mismatch: '..e.name)
    local u=execute("SELECT Element,Width,BrushMenu,BrushImage,Label,Description FROM UIData WHERE Name='"..e.name.."'",true)
    assert(#u==1 and u[1][1]==e.element and u[1][2]==e.width and (u[1][3]=='paths' or u[1][3]==nil) and u[1][4]=='img/buildCategories/trims.svg' and u[1][5]=='[FloatingPaths_BridgePath_Name]' and u[1][6]=='[FloatingPaths_BridgePath_Description]','bridge UI row differs: '..e.name)
    local k=execute("SELECT Class FROM InternetworkElementClasses WHERE Element='"..e.element.."'",true)
    assert(#k==1 and k[1][1]=='Path','bridge network class differs: '..e.name)
end
function M.Install()
    local d=api.database
    for _,name in ipairs({'ExecuteSQL','BindComplete','Step','GetAllResults','GetState','GetReadOnly','SetReadOnly'}) do
        if not d or type(d[name])~='function' then return false,'database API unavailable: '..name end
    end
    if type(d.State_Error)~='number' then return false,'database error state unavailable' end
    if not api.entity or type(api.entity.FindPrefab)~='function' then return false,'prefab lookup unavailable' end
    for _,e in ipairs(entries) do
        local prefab=api.entity.FindPrefab(e.element)
        if not prefab or prefab==0 then return false,'packed bridge prefab unavailable: '..e.element end
    end
    local ok,why=pcall(function()
        local missing={}
        for _,e in ipairs(entries) do
            local c=counts(e);assert(c and #c==3,'bridge counts unavailable')
            if c[1]==1 and c[2]==1 and c[3]==1 then verify(e)
            else assert(c[1]==0 and c[2]==0 and c[3]==0,'partial or conflicting bridge catalog: '..e.name);missing[#missing+1]=e end
        end
        if #missing==0 then return end
        local readonly=d.GetReadOnly('Paths');assert(type(readonly)=='boolean','database readonly state unavailable')
        local changed,transaction=false,false
        local success,err=pcall(function()
            if readonly then assert(d.SetReadOnly('Paths',false)~=false,'cannot enable catalog write');changed=true end
            execute('BEGIN');transaction=true
            for _,e in ipairs(missing) do for _,sql in ipairs(e.inserts) do execute(sql) end end
            for _,e in ipairs(entries) do verify(e) end;execute('COMMIT');transaction=false
        end)
        if transaction then pcall(execute,'ROLLBACK') end
        local restored,restoreError=true,nil
        if changed then restored,restoreError=pcall(d.SetReadOnly,'Paths',readonly) end
        if not restored or restoreError==false or d.GetReadOnly('Paths')~=readonly then error('cannot restore Paths readonly state: '..tostring(restoreError)) end
        if not success then error(err) end
    end)
    notice(ok and 'ready widths=4,6,8 icon=img/buildCategories/trims.svg' or ('unavailable '..tostring(why)))
    return ok,why
end
return M
