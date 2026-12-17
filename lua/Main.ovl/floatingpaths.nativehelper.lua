local g=_G
local M={}
local attempts=0
local ready=false
local terminal=false
local initializing=false
local status='not tested'
function M.Run(source)
 if ready or terminal or initializing then return status end
 if attempts>=3 then terminal=true;return status end
 attempts=attempts+1;initializing=true
 local p=g.package
 if g.type(p)~='table' or g.type(p.loadlib)~='function' then
  status='folder guest helper unavailable';terminal=true;initializing=false;return status
 end
 local symbol='FP_Initialize'
 if source=='save' then symbol='FP_InitializeFromSave'
 elseif source=='configure' then symbol='FP_InitializeFromConfigure'
 elseif source=='transition' then symbol='FP_InitializeFromTransition' end
 local ok,fn=g.pcall(p.loadlib,'Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll',symbol)
 if not ok or g.type(fn)~='function' then
  status='folder guest helper load failed';terminal=true;initializing=false;return status
 end
 -- Existing argument slots provide the native three-state result without Lua imports.
 local called,active,retryable=g.pcall(fn,false,true)
 initializing=false
 if not called then status='folder guest helper call failed';terminal=true
 elseif active==true then ready=true;terminal=true;status='folder guest helper active'
 elseif active==false and retryable==true and attempts<3 then
  status='helper waiting for next frontend load event'
 else status='HELPER INACTIVE - main menu: F8 retry';terminal=true end
 return status
end
local prepared=false
local firstParkConfigured=false
local wrappers={}
local notifyStatus
local worldAPI
local function worldName(method)
 if g.type(worldAPI)~='table' or g.type(worldAPI[method])~='function' then return nil end
 local ok,name=g.pcall(worldAPI[method])
 if ok and g.type(name)=='string' then return g.string.lower(name)end
 return nil
end
local function restore()
 for _,item in g.ipairs(wrappers)do
  if item.owner[item.name]==item.wrapper then item.owner[item.name]=item.original end
 end
 wrappers={}
end
local function trigger(source)
 local result=M.Run(source)
 if ready or terminal then restore()end
 if g.type(notifyStatus)=='function' then g.pcall(notifyStatus,result)end
end
function M.Prepare(save,transitions,world,notify,game)
 if prepared then return status end
 notifyStatus=notify;worldAPI=world
 -- The frontend version display is a second, real menu entry point. It only
 -- arms the menu startup watcher; it never activates hooks or checks keys in a park.
 if g.type(game)=='table'and g.type(game.GetVersionString)=='function'then
  local originalVersion=game.GetVersionString
  game.GetVersionString=function(...)
   if M.WatchMenu then g.pcall(M.WatchMenu)end
   return originalVersion(...)
  end
 end
 local function wrap(owner,name,source,qualifies)
  if g.type(owner)~='table' or g.type(owner[name])~='function' then return end
  local original=owner[name]
  local fired=false
  local wrapper=function(...)
   if not fired and not ready and not terminal and not initializing and qualifies(...)then
    fired=true;trigger(source)
   end
   return original(...)
  end
  wrappers[#wrappers+1]={owner=owner,name=name,original=original,wrapper=wrapper}
  owner[name]=wrapper
 end
 -- Each of the two existing frontend boundaries may try once. No timer or
 -- preview/frame hook is installed;never try after real-park configuration.
 wrap(save,'RequestLoad','save',function()return worldName('GetActive')=='startscreen' end)
 wrap(transitions,'GetTransitionMaker','transition',function(start,finish)
  return worldName('GetActive')=='startscreen' and g.type(start)=='string' and g.string.lower(start)=='startscreen' and
   g.type(finish)=='string' and g.string.lower(finish)~='startscreen'
 end)
 if #wrappers==0 then status='pre-load helper hooks unavailable';return status end
 -- Reserve only;the existing frontend event still owns guarded activation.
 -- No timer,frame,preview or post-load retry is added.
 local p=g.package
 if g.type(p)=='table' and g.type(p.loadlib)=='function' then
  local ok,reserve=g.pcall(p.loadlib,'Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll','FP_PrepareRelay')
  if ok and g.type(reserve)=='function' then g.pcall(reserve,false,true)end
 end
 prepared=true;status='helper pending - automatic menu startup'
 return status
end
function M.Seal()
 local name=worldName('GetCurrent')
 -- Menu configuration is too early during intro cleanup.
 -- MenuActivated owns that existing attempt at the later frontend boundary.
 if name=='startscreen' then return status end
 if name==nil or name=='' or name=='introsequence' or name=='startscreen' then return status end
 -- Called at the start of Probe.OnWorldConfigure,before span publication.
 -- One first-park opportunity only;never on reload or later runtime events.
 if not firstParkConfigured then
  firstParkConfigured=true
  if prepared and not ready and not terminal then trigger('configure')end
 end
 restore()
 if prepared and not ready and not terminal then
  terminal=true
  status=attempts==0 and 'HELPER INACTIVE - main menu: F8 retry' or 'HELPER INACTIVE - main menu: F8 retry'
  if g.type(notifyStatus)=='function' then g.pcall(notifyStatus,status)end
 end
 return status
end
-- Late frontend boundary only. Never activate from a park's activation callback.
local menuActivationSeen=false
function M.MenuActivated()
 if M.WatchMenu then M.WatchMenu()end
 if menuActivationSeen or not prepared or ready or terminal then return status end
 if worldName('GetCurrent')~='startscreen' or worldName('GetActive')~='startscreen' then return status end
 menuActivationSeen=true
 trigger('menu')
 return status
end
-- Main-menu-only automatic recovery and F8 fallback. Never wraps a park frame callback.
local menuWatch
local automaticStopped=false
function M.StopMenuWatch()
 if menuWatch and menuWatch.script.OnAdvance==menuWatch.wrapper then menuWatch.script.OnAdvance=menuWatch.original end
 menuWatch=nil
end
local function publish(s)
 status=s
 if g.type(notifyStatus)=='function'then g.pcall(notifyStatus,status)end
 return status
end
function M.AutomaticRetry(fn)
 if ready or automaticStopped then return status end
 if worldName('GetCurrent')~='startscreen'or worldName('GetActive')~='startscreen'then return status end
 local called,active,retryable=g.pcall(fn,false,true)
 if called and active==true then
  ready=true;terminal=true;restore();M.StopMenuWatch();return publish('folder guest helper active')
 end
 if called and active==false and retryable==true then
  if status~='helper pending - automatic menu startup'then publish('helper pending - automatic menu startup')end
  return status
 end
 automaticStopped=true
 return publish('HELPER INACTIVE - automatic startup stopped; F8 retry')
end
function M.ManualRetry()
 if worldName('GetCurrent')~='startscreen'or worldName('GetActive')~='startscreen'then return publish('retry requires main menu')end
 if ready then return publish('folder guest helper active')end
 local p=g.package
 local ok,fn=g.pcall(p.loadlib,'Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll','FP_RetryFromMenu')
 if not ok or g.type(fn)~='function'then return publish('manual retry unavailable')end
 local called,active,retryable=g.pcall(fn,false,true)
 if called and active==true then
  ready=true;terminal=true;restore();M.StopMenuWatch();return publish('folder guest helper active')
 end
 if called and active==false and retryable==true then return publish('retry failed: memory unavailable; F8 to retry')end
 return publish('retry refused; see helper log')
end
function M.WatchMenu()
 if ready or menuWatch or worldName('GetCurrent')~='startscreen'then return end
 if g.type(worldAPI.GetScript)~='function'then return end
 local ok,script=g.pcall(worldAPI.GetScript,'startscreen')
 if not ok or g.type(script)~='table'or g.type(script.OnAdvance)~='function'then return end
 local keyOK,key=g.pcall(g.package.loadlib,'Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll','FP_MenuRetryKey')
 if not keyOK or g.type(key)~='function'then return end
 local autoOK,auto=g.pcall(g.package.loadlib,'Win64/ovldata/SeanB_WorkingBridges/FloatingPathsGuestHeight.dll','FP_AutoRetryFromMenu')
 if not autoOK or g.type(auto)~='function'then automaticStopped=true end
 local original=script.OnAdvance
 local wrapper=function(self,...)
  original(self,...)
  if ready then M.StopMenuWatch();return end
  if worldName('GetCurrent')=='startscreen'and worldName('GetActive')=='startscreen'then
   local called,pressed=g.pcall(key,false,true)
   if called and pressed==true then M.ManualRetry()
   elseif not automaticStopped then M.AutomaticRetry(auto)end
  end
 end
 menuWatch={script=script,original=original,wrapper=wrapper};script.OnAdvance=wrapper
end
-- Temporary, separately owned status prompt; never replaces game notifications.
local statusNotice
function M.ClearNotice()
 local n=statusNotice
 if not n then return end
 statusNotice=nil
 if n.manager.Advance==n.wrapper then n.manager.Advance=n.original end
 if n.id and n.owner.iPromptStack then g.pcall(n.owner.iPromptStack.HidePrompt,n.owner.iPromptStack,n.id)end
end
function M.InstallNotice(manager,priority,timeAPI)
 if g.type(manager)~='table'or manager.fp144NoticeInstalled or g.type(manager.PrepareUIListeners)~='function'or g.type(manager.Advance)~='function'then return end
 manager.fp144NoticeInstalled=true
 local prepare=manager.PrepareUIListeners
 manager.PrepareUIListeners=function(self,...)
  prepare(self,...)
  if self.fp144NoticeShown or not self.iPromptStack then return end
  self.fp144NoticeShown=true
  M.ClearNotice()
  local text=ready and 'Bridge helper ACTIVE' or 'Bridge helper INACTIVE. Return to the main menu and press F8 to retry.'
  local ok,id=g.pcall(self.iPromptStack.ShowPrompt,self.iPromptStack,priority,{title='SeanB Working Bridges',label=text,items={}}, {})
  if not ok or not id then return end
  local original=manager.Advance
  local notice={manager=manager,owner=self,id=id,original=original,remaining=8}
  notice.wrapper=function(owner,dt,...)
   original(owner,dt,...)
   if owner~=notice.owner or statusNotice~=notice then return end
   local elapsed=dt or 0
   if g.type(timeAPI)=='table'and g.type(timeAPI.GetDeltaTimeUnscaled)=='function'then
    local valid,value=g.pcall(timeAPI.GetDeltaTimeUnscaled)
    if valid and g.type(value)=='number'then elapsed=value end
   end
   if elapsed>0 then notice.remaining=notice.remaining-elapsed end
   if notice.remaining<=0 then M.ClearNotice()end
  end
  statusNotice=notice;manager.Advance=notice.wrapper
 end
end
return M
