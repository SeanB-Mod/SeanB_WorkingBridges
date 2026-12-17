-- Event-driven bridge option. No Advance/update hooks, scans, or timers.
local global=_G
local api=global.api
local type,pcall,pairs,ipairs=global.type,global.pcall,global.pairs,global.ipairs
local Map=require('FloatingPaths.BridgeStyleMap')
local Styles=require('FloatingPaths.BridgeStyles')
local UI=api.ui2
local M={}
local enabled,activeMode=false,nil
local key='floatingPathsBridge'
local coloursMirroring=false
local hookedAPIs=setmetatable({},{__mode='k'})
local function notice(message)
    if api.debug and type(api.debug.AddCrashAnnotationString)=='function' then
        pcall(api.debug.AddCrashAnnotationString,'FloatingPathsBridgeTool/v1',message)
    end
end
local function context()
    UI=api.ui2
    return UI.GetDataStoreContext('submenu','paths','categories','category_1','settings',key)
end
local function currentEntry(mode)
    local data=mode and mode.tEditorData
    if not data then return nil end
    return Map.FromBridge(data.Element) or Map.FromSource(data.Element)
end
local function bridgeMode(mode)
    return mode and mode.tEditorData and Map.FromBridge(mode.tEditorData.Element)~=nil
end
-- Stock Windows.MainHUD creates this exact setting key and off/on IDs.
local function syncTerrain(mode)
    if not UI or type(UI.SetDataStoreElement)~='function' or not mode then return end
    local c=UI.GetDataStoreContext('submenu','paths','categories','category_1','settings','adjustTerrain')
    local bridge=bridgeMode(mode)
    UI.SetDataStoreElement(c,'enabled',not bridge)
    if bridge then UI.SetDataStoreElement(c,'selectedId','off')
    elseif mode.bAdjustTerrainToggle~=nil then
        UI.SetDataStoreElement(c,'selectedId',mode.bAdjustTerrainToggle and 'on' or 'off')
    end
end
-- Lock terrain adjustment at editor initialization and at the actual stock
-- event/helper entry points. No preview/frame polling or navigation changes.
local function lockTerrain(mode)
    if not bridgeMode(mode) then return end
    mode.bAdjustTerrainToggle=false
    mode.tEditorData.bAdjustTerrainToggle=false
    if mode.tInitialEditorData then mode.tInitialEditorData.bAdjustTerrainToggle=false end
    local helper=mode.pathRampHelper
    if helper and type(helper.SetActive)=='function' then helper:SetActive(false) end
    local handlers=mode.tEventHandlers
    if handlers and type(handlers.AdjustTerrainToggle)=='function' and
       handlers.AdjustTerrainToggle~=mode._sbwbTerrainHandler then
        local original=handlers.AdjustTerrainToggle
        local wrapped=function(on,...)
            if bridgeMode(mode) then on=false;mode.bAdjustTerrainToggle=false end
            local result=original(on,...)
            syncTerrain(mode)
            return result
        end
        mode._sbwbTerrainHandler=wrapped
        handlers.AdjustTerrainToggle=wrapped
    end
    syncTerrain(mode)
end
local function sync()
    if not UI or type(UI.SetDataStoreElement)~='function' then return end
    local c=context();local eligible=currentEntry(activeMode)~=nil and Styles.Ready()
    UI.SetDataStoreElement(c,'selectedId',enabled and eligible and 'on' or 'off')
    UI.SetDataStoreElement(c,'enabled',eligible)
    syncTerrain(activeMode)
end
local function copy(data)
    local t={};for k,v in pairs(data)do t[k]=v end;return t
end
-- Native getter writer0x140600840 returns entries containing vColour and
-- zero-based nSortField. It reverses the internal colour conversion first.
local function transferColours(civil,source,destination)
    if not civil or type(civil.GetElementUIFlexiColours)~='function' or
        type(civil.SetElementUIFlexiColour)~='function' then return false end
    local ok,rows=pcall(civil.GetElementUIFlexiColours,civil,source)
    if not ok or type(rows)~='table' then notice('colour getter unavailable');return false end
    coloursMirroring=true
    local success,why=pcall(function()
        local count=0
        for _,row in pairs(rows) do
            count=count+1;if count>4 then error('unexpected colour result count')end
            if type(row)=='table' and (row.nSortField==0 or row.nSortField==1) and row.vColour~=nil then
                civil:SetElementUIFlexiColour(destination,row.nSortField,row.vColour)
            end
        end
    end)
    coloursMirroring=false
    if not success then notice('colour transfer failed: '..tostring(why))end
    return success
end
local function hookColours(civil)
    if not civil or hookedAPIs[civil] then return end
    local original=civil.SetElementUIFlexiColour
    if type(original)~='function' then return end
    hookedAPIs[civil]=true
    civil.SetElementUIFlexiColour=function(self,element,slot,value,...)
        local result=original(self,element,slot,value,...)
        if not coloursMirroring and (slot==0 or slot==1) then
            local bridge=Map.FromBridge(element)
            local source=Map.FromSource(element)
            local target=bridge and bridge.source or (source and source.bridge)
            if target then
                coloursMirroring=true
                local ok,why=pcall(original,self,target,slot,value)
                coloursMirroring=false
                if not ok then notice('colour mirror failed: '..tostring(why))end
            end
        end
        return result
    end
end
function M.RouteData(data,civil)
    if type(data)~='table' or type(data.Element)~='string' then return data end
    local bridge=Map.FromBridge(data.Element)
    local entry=bridge or Map.FromSource(data.Element)
    if not entry then
        if data.Element:sub(1,4)=='PAT_' then enabled=false end
        return data
    end
    if not Styles.Ready() then
        enabled=false
        local t=copy(data);t.Element=entry.source;t.sIdent=entry.ui
        return t
    end
    -- A copied legacy bridge enables bridge mode. Explicit toggle-off wins.
    if bridge and not data._fpToggleOff then enabled=true end
    local t=copy(data);t._fpToggleOff=nil
    t.Element=enabled and entry.bridge or entry.source
    t.sIdent=entry.ui -- Keep the ordinary style highlighted in the menu.
    if enabled then t.bAdjustTerrainToggle=false end
    if enabled and not bridge then transferColours(civil,entry.source,entry.bridge)end
    return t
end
function M.Select(on)
    local mode=activeMode;local entry=currentEntry(mode)
    if not entry or not Styles.Ready() then enabled=false;sync();return false end
    if type(mode.RequestSwitchEditor)~='function' then return false end
    enabled=on==true
    local data=copy(mode.tEditorData)
    data.Element=entry.source;data._fpToggleOff=not enabled;data.sIdent=entry.ui
    -- Existing editor switch queues preview cancellation on the game thread;
    -- never replace a live foundation's type directly in a UI callback.
    -- The editor starts the requested preview even when the copied settings
    -- already show Replace. Mirror the stock ReplaceMode handler on either toggle.
    local preview=data.bReplaceMode and 'ReplaceConnection' or 'BuildJunction'
    mode:RequestSwitchEditor('Building',preview,data)
    sync();return true
end
function M.OnStepperChanged(_,index,item,setting)
    if type(setting)=='table' then setting=setting[#setting]end
    if setting=='adjustTerrain' and bridgeMode(activeMode) then lockTerrain(activeMode);return end
    if setting~=key then return end
    if item~='on' and item~='off' then return end
    if index~=0 and index~=1 then return end
    M.Select(item=='on')
end
local function ensureRow()
    local c=context()
    for k,v in pairs({id=key,label='[FloatingPaths_BridgePath_Name]',enabled=false,itemRendererClass=1,sortField=1.5,selectedId='off'})do UI.SetDataStoreElement(c,k,v)end
    for i,id in ipairs({'off','on'})do
        local item=UI.GetDataStoreContext(c,'items',id)
        UI.SetDataStoreElement(item,'id',id)
        UI.SetDataStoreElement(item,'label',id=='on'and'[BuildingMode_ReplaceModeOn]'or'[BuildingMode_ReplaceModeOff]')
        UI.SetDataStoreElement(item,'sortField',i-1)
    end
    sync()
end
function M.AttachHUD(self)
    if global.rawget(self,'_fp85ListenerReady')then return true end
    ensureRow()
    if not self.tUIListeners or not self.hudUI or type(self.hudUI.AddListener_SubMenu_StepperChanged)~='function'then return false end
    local token=self.hudUI:AddListener_SubMenu_StepperChanged(M.OnStepperChanged,self)
    self.tUIListeners[#self.tUIListeners+1]=token
    self._fp85ListenerReady=true
    notice('FP86 bridge stepper bound')
    return true
end
function M.HookHUD(hud)
    if hud._fp85BridgeTool then return end
    hud._fp85BridgeTool=true
    local init=hud._InitSubMenuDatastore
    if type(init)=='function' then
        hud._InitSubMenuDatastore=function(self,...)
            local result=init(self,...)
            ensureRow();return result
        end
    end
    local listeners=hud.AddUIListeners
    if type(listeners)=='function' then
        hud.AddUIListeners=function(self,...)
            local result=listeners(self,...)
            self._fp85ListenerReady=nil
            M.AttachHUD(self)
            return result
        end
    end
    local remove=hud.RemoveUIListeners
    if type(remove)=='function'then
        hud.RemoveUIListeners=function(self,...)
            self._fp85ListenerReady=nil
            return remove(self,...)
        end
    end

end
function M.BindMode(mode)
    local civil=mode.CivilEngAPI or api.world.GetWorldAPIs().civileng
    hookColours(civil)
    mode.tEditorData=M.RouteData(mode.tEditorData,civil)
    if mode.tInitialEditorData then mode.tInitialEditorData=mode.tEditorData end
    activeMode=mode;lockTerrain(mode);sync()
    if type(api.world.GetScript)=='function'and type(api.world.GetActive)=='function'then
        local script=api.world.GetScript(api.world.GetActive())
        if script and script.mainHUD then M.AttachHUD(script.mainHUD)end
    end
end
function M.HookPathHelper(helper)
    if helper._fp85ModeBinding then return end
    helper._fp85ModeBinding=true
    local setActive=helper.SetActive
    if type(setActive)=='function' then
        helper.SetActive=function(self,on,...)
            if bridgeMode(self.buildingMode) then on=false end
            return setActive(self,on,...)
        end
    end
    local init=helper.Init
    if type(init)=='function'then
        helper.Init=function(self,...)
            local result=init(self,...)
            if self.buildingMode then M.BindMode(self.buildingMode)end
            return result
        end
    end
end
local heightContext='BuildingModeKeyboard'
local function bridgeHeightTrace(message)
    pcall(api.debug.AddCrashAnnotationString,'FloatingPathsGyroRoutes/v1','BRIDGE HEIGHT '..message)
end
local function bridgeAnchor(self)
    local active=self.tActiveData
    local junction=self._fpBridgeStartJunction
    local civil=self.api and self.api.civileng
    if active and junction and civil and civil:IsJunction(junction)==true then
        return api.transform.CalculateWorldTransform(junction)
    end
    local helper=active and active.buildingHelper
    return helper and (helper.startJunctionTransQ or helper.curveStartJunctionTransQ)
end
local function endBridgeHeightDrag(self)
    if not self._fpBridgeHeightDragging then return end
    self._fpBridgeHeightDragging=nil
    self._fpBridgeHeightPlane=nil
    self.cameraModeManagerAPI:SetVerticalLockMode(false)
    self.cameraModeManagerAPI:SetCameraUnlockedOnGivenAxis()
end
local function hookPlacementControls(mode)
    -- Preview and foundation distances are in metres. CheckSnapRange halves
    -- GetMinLength, so retain the previous 2 m snap floor separately.
    local shortSpan=2
    -- Alt explicitly asks for a free endpoint. The stock snap radius can
    -- exceed the entire short section. Use the raw horizontal position and
    -- keep it free through mouse release until the player moves away.
    local function freeEndpoint(self)
        self.cursorSnapEntity,self.cursorSnapType,self.snappedCursorTransform=nil,nil,nil
    end
    local function canDetach(self,anchor)
        if not self.cursorSnapEntity then return true end
        local a,p=anchor:GetPos(),self.cursorTransform:GetPos()
        local dx,dz=p:GetX()-a:GetX(),p:GetZ()-a:GetZ()
        return dx*dx+dz*dz>=shortSpan*shortSpan-.0001
    end
    local function capDistance(original)
        return function(self,...)
            local minimum=original(self,...)
            if bridgeMode(self) then return math.min(minimum,shortSpan) end
            return minimum
        end
    end
    local stockMin,stockSnap=mode.GetMinLength,mode.CheckSnapRange
    if type(stockMin)=='function' then
        mode.GetMinLength=capDistance(stockMin)
        if type(stockSnap)=='function' then
            mode.CheckSnapRange=function(self,length,...)
                if bridgeMode(self) and length<shortSpan and length<0.5*stockMin(self) then
                    return false
                end
                return stockSnap(self,length,...)
            end
        end
    end
    if type(mode.GetMinDistForJunction)=='function' then
        mode.GetMinDistForJunction=capDistance(mode.GetMinDistForJunction)
    end
    local bindings,update,shutdown=mode._SetUpPathEventBindings,mode._UpdateCursor,mode.Shutdown
    if type(bindings)~='function' or type(update)~='function' or type(shutdown)~='function' then return end
    local RaycastUtils=require('Helpers.RaycastUtils')
    local priorities=require('Helpers.ControlContextPriorities')
    local beginPreview=mode._BeginPreview
    local function results(...)return {n=global.select('#',...),...}end
    if type(beginPreview)=='function' then
        mode._BeginPreview=function(self,helper,...)
            local _,junction=...
            if helper~='BuildJunctionAndConnection' or not bridgeMode(self) then junction=nil end
            local result=results(beginPreview(self,helper,...))
            self._fpBridgeStartJunction=junction
            return (global.unpack or table.unpack)(result,1,result.n)
        end
    end
    mode._SetUpPathEventBindings=function(self,...)
        bindings(self,...)
        if not bridgeMode(self) then return end
        local input=self.InputManagerAPI
        if input:IsKeyboardTemporaryContextActive(heightContext) then
            input:RemoveKeyboardTemporaryContext(heightContext)
        end
        input:CreateKeyboardTemporaryContext(heightContext,{tButtons={
            IncreasePathSize='Editors_IncreaseBrushSize',
            DecreasePathSize='Editors_DecreaseBrushSize',
            FloatingPathsBridgeHeight='Editors_WalkwayHeightModifier',
        }},priorities.BuildingMode)
        bridgeHeightTrace('path context installed')
        local loaded,helper=pcall(require,'Editors.Building.BuildJunctionAndConnection')
        if loaded and type(helper)=='table' then
            M.HookBridgeHeightHelper(helper)
            bridgeHeightTrace('loaded helper bound='..tostring(helper._fpBridgeHeightHelper==true))
        else
            bridgeHeightTrace('loaded helper unavailable')
        end
        self.inputEventHandler:AddKeyHeldEvent('FloatingPathsBridgeHeight',false,function()
            local anchor=bridgeAnchor(self)
            if not self._fpBridgeHeightInputSeen then
                self._fpBridgeHeightInputSeen=true
                bridgeHeightTrace('input received anchor='..tostring(anchor~=nil)..' snapped='..tostring(self.cursorSnapEntity~=nil))
            end
            if not bridgeMode(self) or not anchor or not self.cursorTransform or
               self.tEditorData.bReplaceMode or self.internetworkCursorSnapEntity or
               self.axisPositioning:IsStarted() or not canDetach(self,anchor) then return false end
            if self._fpBridgeHeightDragging then return false end
            local start=RaycastUtils.GetCursorRaycast(self.InputManagerAPI,self.inputEntity)
            local uv=api.input.GetMousePositionUV()
            if not start or not uv then return false end
            local pos=self.cursorTransform:GetPos()
            local dx,dy,dz=pos:GetX()-start:GetX(),pos:GetY()-start:GetY(),pos:GetZ()-start:GetZ()
            local distance=math.sqrt(dx*dx+dy*dy+dz*dz)
            local plane={y=pos:GetY(),transform=self.cursorTransform,mouseY=uv:Y(),
                scale=math.max(8,math.min(300,distance))}
            if self.cursorSnapEntity then
                self._fpBridgeFreePoint=pos
                freeEndpoint(self)
            end
            self._fpBridgeHeightPlane=plane
            self._fpBridgeHeightDragging=true
            self._fpBridgeHeightAnchor=anchor:GetPos()
            self._fpBridgeHeightY=pos:GetY()
            self.cameraModeManagerAPI:SetVerticalLockMode(true)
            bridgeHeightTrace('screen drag started')
            return false
        end)
        self.inputEventHandler:AddKeyReleasedEvent('FloatingPathsBridgeHeight',false,function()
            endBridgeHeightDrag(self)
            return false
        end)
    end
    mode._UpdateCursor=function(self,...)
        local anchor=bridgeAnchor(self)
        local original=self._fpBridgeHeightAnchor
        local current=anchor and anchor:GetPos()
        if original and (not bridgeMode(self) or not current or
            math.abs(original:GetX()-current:GetX())+math.abs(original:GetY()-current:GetY())+
            math.abs(original:GetZ()-current:GetZ())>.01) then
            endBridgeHeightDrag(self)
            self._fpBridgeFreePoint=nil
            self._fpBridgeHeightAnchor,self._fpBridgeHeightY=nil,nil
        end
        if self._fpBridgeHeightDragging then
            local plane=self._fpBridgeHeightPlane
            local uv=api.input.GetMousePositionUV()
            if uv then
                local delta=math.max(-100,math.min(100,(plane.mouseY-uv:Y())*plane.scale))
                self._fpBridgeHeightY=plane.y+delta
                self.cursorTransform=plane.transform:WithPos(plane.transform:GetPos():WithY(self._fpBridgeHeightY))
                if math.abs(delta)>.10 and not plane.logged then
                    plane.logged=true
                    bridgeHeightTrace(string.format('cursor delta=%.3f',delta))
                end
            end
            return
        end
        update(self,...)
        local free=self._fpBridgeFreePoint
        if free then
            local p=self.cursorTransform and self.cursorTransform:GetPos()
            if p and self._fpBridgeHeightY and not self.internetworkCursorSnapEntity and
               not self.tEditorData.bReplaceMode and
               (p:GetX()-free:GetX())^2+(p:GetZ()-free:GetZ())^2<=.25^2 then
                freeEndpoint(self)
            else
                self._fpBridgeFreePoint=nil
            end
        end
        if self._fpBridgeHeightY and not self.cursorSnapEntity and self.cursorTransform then
            self.cursorTransform=self.cursorTransform:WithPos(self.cursorTransform:GetPos():WithY(self._fpBridgeHeightY))
        end
    end
    mode.Shutdown=function(self,...)
        endBridgeHeightDrag(self)
        self._fpBridgeFreePoint=nil
        self._fpBridgeHeightAnchor,self._fpBridgeHeightY,self._fpBridgeStartJunction=nil,nil,nil
        return shutdown(self,...)
    end
end

function M.HookBridgeHeightHelper(helper)
    local original=helper._FindBestParams
    if helper._fpBridgeHeightHelper or type(original)~='function' then return end
    helper._fpBridgeHeightHelper=true
    helper._FindBestParams=function(self,mode,isConnector,...)
        local transform,startControl,endControl=original(self,mode,isConnector,...)
        -- Stock path geometry flattens its cursor-derived transform here.
        -- Override only the free endpoint, after horizontal controls are solved.
        if not isConnector and mode._fpBridgeHeightY and not mode._fpBridgeHeightHelperSeen then
            mode._fpBridgeHeightHelperSeen=true
            bridgeHeightTrace('free endpoint calculation reached')
        end
        if not isConnector and transform and bridgeMode(mode) and mode._fpBridgeHeightY and
           not mode:GetCursorSnapEntity(true) then
            local p=transform:GetPos()
            if math.abs(p:GetY()-mode._fpBridgeHeightY)>.02 then
                if not mode._fpBridgeHeightEndpointLogged then
                    mode._fpBridgeHeightEndpointLogged=true
                    bridgeHeightTrace(string.format('helper endpoint %.3f -> %.3f',p:GetY(),mode._fpBridgeHeightY))
                end
                transform=transform:WithPos(p:WithY(mode._fpBridgeHeightY))
            end
        end
        return transform,startControl,endControl
    end
end

function M.HookBuildingMode(mode)
    if mode._fp85BridgeTool then return end
    mode._fp85BridgeTool=true
    hookPlacementControls(mode)
    -- FP214: grow the native finite search bound with the actual cursor.
    -- No global NetworkUtils edit, fixed bridge cap, subdivisions or new clicks.
    local stockMax=mode.GetMaxLength
    local function dragLimit(self,junction)
        local stock=stockMax(self)
        if not bridgeMode(self) then return stock end
        local active=self.tActiveData
        local helper=active and active.buildingHelper
        local anchor=helper and (helper.startJunctionTransQ or helper.curveStartJunctionTransQ)
        if junction and api.transform and type(api.transform.CalculateWorldTransform)=='function' then
            anchor=api.transform.CalculateWorldTransform(junction)
        end
        if not anchor or type(self.GetRawCursorTransform)~='function' then return stock end
        local cursor=self:GetRawCursorTransform()
        if not cursor then return stock end
        local a,b=anchor:GetPos(),cursor:GetPos()
        local dx,dy,dz=b:GetX()-a:GetX(),b:GetY()-a:GetY(),b:GetZ()-a:GetZ()
        local distance=math.sqrt(dx*dx+dy*dy+dz*dz)
        if distance~=distance or distance==math.huge then return stock end
        return math.max(stock,distance+stock)
    end
    if type(stockMax)=='function' then
        mode.GetMaxLength=function(self,...)return dragLimit(self)end
        local stockJunction=mode.GetMaxDistForJunction
        if type(stockJunction)=='function' then
            mode.GetMaxDistForJunction=function(self,junction,...)
                if bridgeMode(self) then return dragLimit(self,junction)end
                return stockJunction(self,junction,...)
            end
        end
    end
    local init=mode.Init
    if type(init)=='function' then
        mode.Init=function(self,environment,buildType,data,...)
            local civil=api.world.GetWorldAPIs().civileng
            hookColours(civil)
            -- Building also covers other tools such as fences.
            if type(data)~='table' or type(data.Element)~='string' or
               not (Map.FromSource(data.Element) or Map.FromBridge(data.Element)) then
                enabled=false
            end
            data=M.RouteData(data,civil)
            local result=init(self,environment,buildType,data,...)
            M.BindMode(self);return result
        end
    end
    for _,name in ipairs({'GetUIElementForNetworkElement','GetBrushMenuForElement'})do
        local original=mode[name]
        if type(original)=='function' then
            mode[name]=function(self,element,...)
                local entry=Map.FromBridge(element)
                return original(self,entry and entry.source or element,...)
            end
        end
    end
    -- Toggling bridge mode and changing styles both restart Building.
    -- Only carry the setting through that internal editor transition.
    local transitionOut=mode.TransitionOut
    if type(transitionOut)=='function' then
        mode.TransitionOut=function(self,nextMode,...)
            self._fpContinueBuilding=nextMode=='Building'
            return transitionOut(self,nextMode,...)
        end
    end
    local shutdown=mode.Shutdown
    if type(shutdown)=='function' then
        mode.Shutdown=function(self,...)
            if activeMode==self then
                if not self._fpContinueBuilding then enabled=false end
                activeMode=nil
                sync()
            end
            self._fpContinueBuilding=nil
            return shutdown(self,...)
        end
    end
end
function M.Reset()enabled=false;activeMode=nil end
function M.HookPathPicker(helper)
    if helper._fp85BridgePicker then return end
    helper._fp85BridgePicker=true
    local original=helper.Confirm
    if type(original)~='function'then return end
    helper.Confirm=function(self,mode,...)
        if self.bPickerStarted and self.nSnapEntityToCopy then
            local civil=self.civileng
            local getter=self.nSnapType==civil.InstanceType_Connection and civil.GetConnectionNetworkElementWidth or civil.GetJunctionNetworkElementWidth
            local _,element=getter(civil,self.nSnapEntityToCopy)
            local entry=Map.FromBridge(element)
            if entry then
                if not Styles.Ready()then return 'commit'end
                local size=self.sSelectedWidth
                if size~='Small'and size~='Medium'and size~='Large'then return original(self,mode,...)end
                local source=entry.source:gsub('^PAT_[^_]+_','PAT_'..size..'_')
                local target=Map.FromSource(source)
                if target then
                    civil:SetElementUIFlexiColoursFromInstance(self.nSnapEntityToCopy,source)
                    transferColours(civil,source,target.bridge)
                    enabled=true
                    mode.iUIMode:OnModeEvent('BuildCommand','buildelement:'..target.ui,true)
                    return self:_BeginPreviewOfNextOperation(mode)
                end
            end
        end
        return original(self,mode,...)
    end
end
M.TransferColours=transferColours
M.IsEnabled=function()return enabled end
return M
