-- Random but reproducible operations on a display tree, with a capture every few frames.
display.setStatusBar( display.HiddenStatusBar )
local seed = SEED or 1
local s = seed * 7919 + 17
local function rnd( n ) s = ( s * 16807 ) % 2147483647; return s % n + 1 end
local W, H = 640, 960
local groups, objs, snaps = {}, {}, {}
local root = display.newGroup(); groups[1] = root; root.x, root.y = 0.23, 0.31 -- away from exact half pixels, which GL and Vulkan may round differently
local function pick( t ) return #t > 0 and t[rnd( #t )] or nil end
local function alive( o ) return o and o.parent ~= nil end
local function color( o ) if o.setFillColor then o:setFillColor( rnd( 100 ) / 100, rnd( 100 ) / 100, rnd( 100 ) / 100, 0.4 + rnd( 60 ) / 100 ) end end
local function depth( g ) local d = 0; while g and g.parent do g = g.parent; d = d + 1 end; return d end
local function newObj()
	local g = pick( groups ); if not alive( g ) then g = root end
	local k, x, y, o = rnd( 12 ), rnd( W ), rnd( H )
	if k <= 3 then o = display.newRect( g, x, y, 10 + rnd( 60 ), 10 + rnd( 60 ) )
	elseif k == 4 then o = display.newCircle( g, x, y, 5 + rnd( 30 ) )
	elseif k == 5 then o = display.newText( g, "txt" .. rnd( 99 ), x, y, native.systemFont, 14 + rnd( 20 ) )
	elseif k == 6 then o = display.newLine( g, x, y, rnd( W ), rnd( H ) ); o:setStrokeColor( rnd( 100 ) / 100, 1, 0 ); o.strokeWidth = rnd( 6 )
	elseif k == 7 then o = display.newRoundedRect( g, x, y, 40, 30, 8 ); o.strokeWidth = 3; o:setStrokeColor( 1, 0, rnd( 100 ) / 100 )
	elseif k == 8 then
		o = display.newSnapshot( g, 80, 80 ); o.x, o.y = x, y
		for i = 1, 3 do local r = display.newRect( rnd( 80 ) - 40, rnd( 80 ) - 40, 20, 20 ); color( r ); o.group:insert( r ) end
		o:invalidate(); snaps[#snaps+1] = o
	elseif k >= 10 then -- these are kept on the GPU, unlike most others
		local a = 15 + rnd( 30 )
		o = display.newMesh{ parent = g, x = x, y = y, mode = "indexed", vertices = { -a,-a, a,-a, a,a, -a,a }, indices = { 1,2,3, 1,3,4 } }
		if k == 12 then o.path:setVertex( 2, a + rnd( 20 ), -a ) end
	else
		o = display.newPolygon( g, x, y, { 0,-30, 25,20, -25,20 } )
	end
	if k ~= 8 and k ~= 6 then color( o ) end
	objs[#objs+1] = o
end
local function newGrp()
	local g = pick( groups ); if not alive( g ) or depth( g ) > 7 then g = root end
	local n
	if rnd( 4 ) == 1 then n = display.newContainer( g, 100 + rnd( 200 ), 100 + rnd( 200 ) ); n.x, n.y = rnd( W ), rnd( H )
	else n = display.newGroup(); g:insert( n ) end
	groups[#groups+1] = n
end
local function within( g, o ) while g do if g == o then return true end; g = g.parent end; return false end
local ops = {
	function() newObj() end, function() newObj() end, function() newGrp() end,
	function() local o = pick( objs ); if alive( o ) then o.x, o.y = rnd( W * 2 ) - W / 2, rnd( H * 2 ) - H / 2 end end,
	function() local o = pick( objs ); if alive( o ) then o:translate( rnd( 41 ) - 21, rnd( 41 ) - 21 ) end end,
	function() local o = pick( objs ); if alive( o ) then o.isVisible = not o.isVisible end end,
	function() local o = pick( groups ); if alive( o ) and o ~= root then o.isVisible = not o.isVisible end end,
	function() local o = pick( objs ); if alive( o ) then o.alpha = ( rnd( 5 ) - 1 ) / 4 end end,
	function() local o = pick( groups ); if alive( o ) and o ~= root then o.alpha = ( rnd( 5 ) - 1 ) / 4 end end,
	function() local o = pick( objs ); if alive( o ) then o.isHitTestable = rnd( 2 ) == 1 end end,
	function() local o = pick( groups ); if alive( o ) then o.isHitTestable = rnd( 2 ) == 1 end end,
	function() local o = pick( groups ); if alive( o ) and o ~= root then o.x, o.y = rnd( W ) - W / 2, rnd( H ) - H / 2 end end,
	function() local o = pick( groups ); if alive( o ) and o ~= root then o.rotation = rnd( 360 ); o.xScale = 0.5 + rnd( 100 ) / 100 end end,
	function() local o = pick( objs ); if alive( o ) then o.rotation = rnd( 360 ); o.yScale = 0.5 + rnd( 100 ) / 100 end end,
	function() local o, g = pick( objs ), pick( groups ); if alive( o ) and alive( g ) then g:insert( rnd( g.numChildren + 1 ), o ) end end,
	function() local o, g = pick( groups ), pick( groups ); if alive( o ) and o ~= root and alive( g ) and not within( g, o ) and depth( g ) < 7 then g:insert( o ) end end,
	function() local o = pick( objs ); if alive( o ) then o:toFront() end end,
	function() local o = pick( objs ); if alive( o ) then o:toBack() end end,
	function() if #objs > 150 then local i = rnd( #objs ); local o = table.remove( objs, i ); if alive( o ) then o:removeSelf() end end end,
	function() if #groups > 25 then local i = 1 + rnd( #groups - 1 ); local o = table.remove( groups, i ); if alive( o ) then o:removeSelf() end end end,
	function() local o = pick( objs ); if alive( o ) and o.text then o.text = "new" .. rnd( 999 ) end end,
	function() local o = pick( objs ); if alive( o ) and o.text and rnd( 2 ) == 1 then o.size = 10 + rnd( 30 ) end end,
	function() local o = pick( objs ); if alive( o ) and not o.canvas then color( o ) end end,
	function() local o = pick( objs ); if alive( o ) and o.path and o.path.width and not o.canvas then o.path.width = 10 + rnd( 90 ) end end,
	function() local o = pick( snaps ); if alive( o ) then local c = o.group[1]; if c then c.x = rnd( 80 ) - 40; o:invalidate() end end end,
	function() local o = pick( snaps ); if alive( o ) then local r = display.newRect( rnd( 80 ) - 40, 0, 9, 9 ); color( r ); o.canvas:insert( r ); o:invalidate( "canvas" ) end end,
	function() local o = pick( groups ); if alive( o ) and o ~= root and not o.width0 then o.anchorChildren = rnd( 2 ) == 1 end end,
	function() local o = pick( objs ); if alive( o ) and o.fill and not o.text and not o.canvas and rnd( 2 ) == 1 then o.fill.effect = ( { "filter.invert", "filter.grayscale", "generator.checkerboard" } )[rnd( 3 )] end end,
	function() local o = pick( objs ); if alive( o ) then o.anchorX = rnd( 100 ) / 100 end end,
	function() local o = pick( objs ); if alive( o ) then local b = o.contentBounds end end,
	function() local o = pick( groups ); if alive( o ) then local b = o.contentBounds end end,
}
for i = 1, 12 do newGrp() end
for i = 1, 120 do newObj() end
local f, shots = 0, 0
Runtime:addEventListener( "enterFrame", function()
	f = f + 1
	if f % 3 == 0 then for i = 1, rnd( 4 ) do ops[rnd( #ops )]() end end -- leave quiet frames in between
	if f % 40 == 0 then root.x = rnd( 60 ) - 30 + 0.23 end
	if f % 25 == 0 then
		-- the raw transforms, as seen from Lua
		local sum = 0
		for i = 1, #objs do local o = objs[i]; if alive( o ) then local x, y = o:localToContent( 0, 0 ); sum = ( sum * 31 + math.floor( x * 8 ) + math.floor( y * 8 ) ) % 1000003 end end
		print( "SUM", f, #objs, #groups, sum )
	end
	if f % 100 == 50 then io.stdout:write( "SHOT " .. f .. "\n" ); io.stdout:flush() ; SHOT = f end
	if f > FRAMES then io.stdout:flush(); os.exit( 0 ) end
end )
