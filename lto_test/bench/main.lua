-- Compares two builds of the engine: build this project with each of them and compare the numbers.
-- Every number is "less is better". Results are shown on screen and printed to the console.
display.setStatusBar( display.HiddenStatusBar )

local T = system.getTimer
local results, root = {}, nil

local function add( name, value, unit )
	results[#results + 1] = string.format( "%-26s %8.2f %s", name, value, unit )
	print( "LTO_BENCH " .. results[#results] )
end

local function best( name, fn )
	local b = math.huge
	for i = 1, 9 do collectgarbage() local t = T() fn() b = math.min( b, T() - t ) end
	add( name, b, "ms" )
end

local function micro()
	local o = display.newRect( -50, -50, 10, 10 )
	best( "Lua arithmetic", function() local s = 0 for i = 1, 5e6 do s = s + i * 0.5 - s / 3 end end )
	local function fib( n ) return n < 2 and n or fib( n - 1 ) + fib( n - 2 ) end
	best( "Lua calls", function() fib( 27 ) end )
	best( "read obj.x", function() local v for i = 1, 500000 do v = o.x end end )
	best( "write obj.x", function() for i = 1, 500000 do o.x = -i end end )
	best( "create and remove", function() for i = 1, 5000 do display.newRect( -50, -50, 5, 5 ):removeSelf() end end )
	o:removeSelf()
end

local function build( count )
	root = display.newGroup()
	local all = {}
	for g = 1, count / 100 do
		local group = display.newGroup() root:insert( group )
		for i = 1, 100 do all[#all + 1] = display.newRect( group, math.random( 320 ), math.random( 480 ), 2, 2 ) end
	end
	return all
end

-- Enough objects to make a frame longer than the display refresh interval
local COUNT = 20000
local scenes = {
	{ "frame, 1 of " .. COUNT .. " moves", function( all, f ) all[1].x = f % 300 end },
	{ "frame, all " .. COUNT .. " move", function( all, f ) for i = 1, #all do all[i].x = ( f + i ) % 300 end end },
}

local index, frame, objects, start = 0, 0, nil, 0
local function onFrame()
	frame = frame + 1
	if index > 0 then
		scenes[index][2]( objects, frame )
		if frame == 20 then start = T() end
		if frame < 140 then return end
		add( scenes[index][1], ( T() - start ) / 120, "ms" )
		root:removeSelf()
	end
	index, frame = index + 1, 0
	if scenes[index] then objects = build( COUNT ) return end
	Runtime:removeEventListener( "enterFrame", onFrame )
	for i = 1, #results do
		local text = display.newText( results[i], 8, 20 + i * 24, native.systemFont, 13 )
		text.anchorX = 0
	end
end

display.newText( "Measuring...", 160, 460, native.systemFont, 12 )
timer.performWithDelay( 500, function() micro() Runtime:addEventListener( "enterFrame", onFrame ) end )
