-- Exercise the same dispatcher contract without requiring game files.
local guard = dofile("lua/Main.ovl/floatingpaths.lifecyclesafety.lua")
local running = coroutine.running
local main = {}
local callback = function() end
main.CallOnContentEx = function(value)
    local mayYield = coroutine.running() ~= nil
    callback(value)
    if mayYield then coroutine.yield("scheduled") end
    return value
end
assert(guard.Install(main,coroutine))
local installed = main.CallOnContentEx
assert(guard.Install(main,coroutine) and installed == main.CallOnContentEx)
callback = function(value)
    local thread, isMain = coroutine.running()
    assert(thread and isMain)
    if value == "outer" then assert(main.CallOnContentEx("inner") == "inner") end
end
assert(main.CallOnContentEx("outer") == "outer")
assert(coroutine.running == running)
callback = function() error("sentinel") end
local ok, err = pcall(main.CallOnContentEx, "failure")
assert(not ok and tostring(err):find("sentinel",1,true))
assert(coroutine.running == running)
callback = function()
    local thread,isMain = coroutine.running()
    assert(thread and not isMain)
end
local co = coroutine.create(function() return main.CallOnContentEx("coroutine") end)
local resumed, value = coroutine.resume(co)
assert(resumed and value == "scheduled" and coroutine.status(co) == "suspended")
resumed,value = coroutine.resume(co)
assert(resumed and value == "coroutine" and coroutine.status(co) == "dead")
assert(coroutine.running == running)
print("PASS lifecycle guard scope, nested callbacks, errors and coroutine yields")

local nestedGuard=dofile("lua/Main.ovl/floatingpaths.lifecyclesafety.lua")
local dispatcher={}
function dispatcher.CallOnContentEx(callback)
    local function check()
        return coroutine.running()~=nil
    end
    assert(not check())
    callback()
end
assert(nestedGuard.Install(dispatcher,coroutine))
dispatcher.CallOnContentEx(function()
    local thread,isMain=coroutine.running()
    assert(thread and isMain)
end)
local savedDebug=debug
debug=nil
dispatcher.CallOnContentEx(function()
    local worker=coroutine.create(function()
        local thread,isMain=coroutine.running()
        assert(thread and not isMain)
    end)
    assert(coroutine.resume(worker))
end)
debug=savedDebug
assert(coroutine.running==running)
print('PASS nested dispatcher helper and coroutine identity without stack inspection')
