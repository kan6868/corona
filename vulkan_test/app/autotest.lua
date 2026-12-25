-- Goes through the scenes once per backend and takes a picture of each. With both sets there, it counts the pixels that
-- differ, shows the worst scenes, and writes a report. Everything ends up in the project sandbox (system.DocumentsDirectory):
--    gl-01.png ... vk-01.png ...    one picture per scene
--    ket-qua.png                    the final screen
--    bao-cao.html                   every scene side by side, opened in the browser at the end
local M = {}
local HOLD = 8 -- frames per scene: snapshots, canvases and captures need a few
local DOCS = system.DocumentsDirectory
local W, H = 640, 960

-- With Vulkan there are no vertex attributes to spare, with OpenGL always.
local BACKEND = system.getInfo( "maxVertexAttributes" ) == 0 and "vk" or "gl"
local LABEL = { gl = "OpenGL", vk = "Vulkan" }

local function shot( backend, i ) return ( "%s-%02d.png" ):format( backend, i ) end

local function readFile( name )
	local path = system.pathForFile( name, DOCS ); local file = path and io.open( path, "r" )
	if file then local s = file:read( "*a" ); file:close(); return s end
end

local function writeFile( name, text )
	local file = io.open( system.pathForFile( name, DOCS ), "w" ); file:write( text ); file:close()
end

-- Has config.lua pick another backend. The Simulator notices the change to the project, and starts it again.
local function switchTo( backend )
	local main = system.getInfo( "environment" ) == "simulator" and system.pathForFile( "main.lua", system.ResourceDirectory )
	local file = main and io.open( ( main:gsub( "main%.lua$", "backend.txt" ) ), "w" )
	if file then file:write( backend, "\n" ); file:close() end
	return file ~= nil
end

local function label( parent, text, x, y, size, r, g, b, width )
	local o = display.newText{ parent = parent, text = text, x = x, y = y, width = width, font = native.systemFont, fontSize = size }
	o.anchorX = 0; o:setFillColor( r or 1, g or 1, b or 1 ); return o
end

local function message( ... )
	local group = display.newGroup()
	for i, line in ipairs{ ... } do label( group, line, 30, 380 + i * 50, i == 1 and 34 or 24, 1, 1, i == 1 and 0.4 or 1, W - 60 ) end
	return group
end

----------------------------------------------------------------------------------------------------------------------------
-- Counting pixels that differ, on the GPU: sums over blocks of 8 x 8, twice, then over what is left. No rounding is involved.

local LOOP = [[
	P_DEFAULT vec2 size = CoronaVertexUserData.xy;
	P_DEFAULT vec2 corner = floor( uv * CoronaVertexUserData.zw ) * %s;
	P_DEFAULT float n = 0.0;
	for ( int i = 0; i < %d; i++ ) for ( int j = 0; j < %d; j++ )
	{
		P_DEFAULT vec2 p = corner + vec2( float( i ), float( j ) ) + 0.5;
		if ( p.x < size.x && p.y < size.y ) { %s }
	}
]]
local function kernel( category, name, body )
	local data = {}
	for i, field in ipairs{ "w", "h", "outW", "outH" } do data[i] = { name = field, default = 1, min = 0, max = 16384, index = i - 1 } end
	graphics.defineEffect{ category = category, group = "test", name = name, vertexData = data, fragment = "P_COLOR vec4 FragmentKernel( P_UV vec2 uv )\n{\n" .. body .. "\n}" }
end
kernel( "composite", "count1", LOOP:format( "8.0", 8, 8, "P_DEFAULT vec3 d = abs( texture2D( CoronaSampler0, p / size ).rgb - texture2D( CoronaSampler1, p / size ).rgb ); if ( max( d.r, max( d.g, d.b ) ) > 8.5 / 255.0 ) n += 1.0;" )
	.. "return vec4( n / 255.0, 0.0, 0.0, 1.0 );" )
kernel( "filter", "count2", LOOP:format( "8.0", 8, 8, "n += floor( texture2D( CoronaSampler0, p / size ).r * 255.0 + 0.5 );" )
	.. "return vec4( floor( n / 256.0 ) / 255.0, mod( n, 256.0 ) / 255.0, 0.0, 1.0 );" )
kernel( "filter", "count3", LOOP:format( "0.0", 48, 48, "P_DEFAULT vec4 c = floor( texture2D( CoronaSampler0, p / size ) * 255.0 + 0.5 ); n += c.r * 256.0 + c.g;" )
	.. "return vec4( floor( n / 65536.0 ) / 255.0, floor( mod( n, 65536.0 ) / 256.0 ) / 255.0, mod( n, 256.0 ) / 255.0, 1.0 );" )
graphics.defineEffect{ category = "composite", group = "test", name = "show", fragment = [[
P_COLOR vec4 FragmentKernel( P_UV vec2 uv )
{
	P_COLOR vec3 d = abs( texture2D( CoronaSampler0, uv ).rgb - texture2D( CoronaSampler1, uv ).rgb );
	return vec4( min( d * 6.0, 1.0 ), 1.0 );
}]] }

local function pair( a, b ) return { type = "composite", paint1 = { type = "image", filename = a, baseDir = DOCS }, paint2 = { type = "image", filename = b, baseDir = DOCS } } end

local function pass( w, h, last )
	local outW, outH = last and 1 or math.ceil( w / 8 ), last and 1 or math.ceil( h / 8 )
	local size = last and 8 or 1 -- the last one gets a few pixels, all the same
	return { w = w, h = h, outW = outW, outH = outH, texture = graphics.newTexture{ type = "canvas", width = outW * size, height = outH * size, pixelWidth = outW * size, pixelHeight = outH * size } }
end

local function draw( p, fill, effect )
	local old = p.rect
	p.rect = display.newRect( 0, 0, p.texture.width, p.texture.height )
	p.rect.fill = fill; p.rect.fill.effect = effect
	local e = p.rect.fill.effect; e.w, e.h, e.outW, e.outH = p.w, p.h, p.outW, p.outH
	p.texture:draw( p.rect ); p.texture:invalidate( "cache" )
	if old then old:removeSelf() end
end

-- Calls done( counts ) with the number of pixels per pair of files, or with nil if this does not work here.
local function count( pairsOfFiles, progress, done )
	local probe = display.newImage( pairsOfFiles[1][1], DOCS )
	if not probe then return done( nil ) end
	local w, h = probe.width, probe.height; probe:removeSelf()

	local p1 = pass( w, h ); local p2 = pass( p1.outW, p1.outH ); local p3 = pass( p2.outW, p2.outH, true )
	local spot = display.newImageRect( p3.texture.filename, p3.texture.baseDir, 60, 60 ); spot.x, spot.y = W / 2, 200
	local function image( p ) return { type = "image", filename = p.texture.filename, baseDir = p.texture.baseDir } end

	local counts, i, step, wait = {}, 1, 0, 0
	local function tick()
		step = step + 1
		if step == 1 then progress( i, #pairsOfFiles ); draw( p1, pair( unpack( pairsOfFiles[i] ) ), "composite.test.count1" )
		elseif step == 2 then draw( p2, image( p1 ), "filter.test.count2" )
		elseif step == 3 then draw( p3, image( p2 ), "filter.test.count3" )
		elseif step == 5 then
			local index = i
			display.colorSample( W / 2, 200, function( e )
				local function byte( v ) return math.floor( v * 255 + 0.5 ) end
				counts[index] = byte( e.r ) * 65536 + byte( e.g ) * 256 + byte( e.b )
			end )
		elseif step > 5 then
			wait = wait + 1
			if counts[i] or wait > 60 then
				if not counts[i] then i = #pairsOfFiles end
				i, step, wait = i + 1, 0, 0
				if i > #pairsOfFiles then
					Runtime:removeEventListener( "enterFrame", tick ); spot:removeSelf()
					for _, p in ipairs{ p1, p2, p3 } do p.rect:removeSelf(); p.texture:releaseSelf() end
					done( #counts == #pairsOfFiles and counts or nil, w * h )
				end
			end
		end
	end
	Runtime:addEventListener( "enterFrame", tick )
end

----------------------------------------------------------------------------------------------------------------------------

local CSS = [[<!doctype html><meta charset="utf-8"><title>OpenGL / Vulkan</title><style>
body{font:15px system-ui,sans-serif;background:#181a1f;color:#e8e8e8;margin:24px}h2{font-size:17px;margin:28px 0 8px}
.bad{color:#ff7b72}.known{color:#d8b45a}.ok{color:#7ee787}.r{display:flex;gap:12px}figure{margin:0}figcaption{color:#9aa0aa;margin-bottom:4px}
img{display:block;width:300px;background:#000}.d{position:relative;isolation:isolate;filter:brightness(6)}.d img+img{position:absolute;top:0;left:0;mix-blend-mode:difference}
</style><h1>OpenGL / Vulkan</h1>]]

local function report( rows, info )
	local out = { CSS, "<p>", info, "</p>" }
	for _, r in ipairs( rows ) do
		local a, b = shot( "gl", r.index ), shot( "vk", r.index )
		out[#out+1] = ( '<h2 class="%s">%d. %s: %s</h2><div class="r"><figure><figcaption>OpenGL</figcaption><img src="%s"></figure><figure><figcaption>Vulkan</figcaption><img src="%s"></figure><figure><figcaption>Lệch (sáng gấp 6)</figcaption><div class="d"><img src="%s"><img src="%s"></div></figure></div>' )
			:format( r.class, r.index, r.name, r.text, a, b, a, b )
	end
	writeFile( "bao-cao.html", table.concat( out ) )
end

local function finish( names, known, counts, total )
	local rows, bad = {}, 0
	for i, name in ipairs( names ) do
		local n = counts and counts[i]
		local r = { index = i, name = name, count = n or 0 }
		if not n then r.class, r.text = "known", "không đếm được"
		elseif n == 0 then r.class, r.text = "ok", "khớp"
		else
			r.text = ( "%d pixel lệch (%.2f%%)" ):format( n, 100 * n / total )
			if known[name] then r.class, r.text = "known", r.text .. ", " .. known[name]
			elseif n > total / 1000 then r.class = "bad"; bad = bad + 1
			else r.class = "ok" end
		end
		rows[i] = r
		print( ( "KET QUA %2d %-28s %s%s" ):format( i, name, r.text, r.class == "bad" and "   <<<" or "" ) )
	end
	local rank = { bad = 0, known = 1, ok = 2 }
	table.sort( rows, function( a, b )
		if rank[a.class] ~= rank[b.class] then return rank[a.class] < rank[b.class] end
		if a.count ~= b.count then return a.count > b.count end
		return a.index < b.index
	end )

	local title = not counts and "Không đếm được pixel, xem báo cáo bằng mắt" or bad == 0 and "Vulkan khớp OpenGL" or bad .. " cảnh lệch nhiều"
	print( "KET QUA: " .. title )
	report( rows, title .. ". Một pixel tính là lệch khi có màu khác quá 8/255. Lệch nhiều là trên 0,1% số pixel." )

	local view = display.newGroup()
	display.newRect( view, W / 2, H / 2, W, H ):setFillColor( 0.09, 0.1, 0.12 )
	label( view, title, 20, 34, 32, bad > 0 and 1 or 0.5, bad > 0 and 0.5 or 0.9, 0.5 )
	label( view, "OpenGL", 20, 74, 18, 0.7, 0.7, 0.7 ); label( view, "Vulkan", 160, 74, 18, 0.7, 0.7, 0.7 ); label( view, "Lệch", 300, 74, 18, 0.7, 0.7, 0.7 )
	for k = 1, math.min( 4, #rows ) do
		local r, y = rows[k], 182 + ( k - 1 ) * 200
		local function thumb( x, fill, effect ) local o = display.newRect( view, x, y, 124, 186 ); o.fill = fill; if effect then o.fill.effect = effect end end
		local a, b = shot( "gl", r.index ), shot( "vk", r.index )
		thumb( 82, { type = "image", filename = a, baseDir = DOCS } ); thumb( 222, { type = "image", filename = b, baseDir = DOCS } ); thumb( 362, pair( a, b ), "composite.test.show" )
		local c = r.class == "bad" and { 1, 0.5, 0.45 } or r.class == "known" and { 0.85, 0.7, 0.35 } or { 0.5, 0.9, 0.53 }
		label( view, r.index .. ". " .. r.name .. "\n" .. r.text, 436, y, 18, c[1], c[2], c[3], 194 )
	end
	timer.performWithDelay( 200, function()
		display.save( view, { filename = "ket-qua.png", baseDir = DOCS } )
		print( "Anh va bao cao: " .. system.pathForFile( "", DOCS ) )
		system.openURL( system.pathForFile( "bao-cao.html", DOCS ) )
		label( view, "Chạm vào đây để chạy lại từ OpenGL", 20, H - 20, 20, 0.6, 0.8, 1 )
		view:addEventListener( "tap", function() switchTo( "gl" ); return true end )
	end )
end

-- "play( i )" puts scene "i" up and returns its group, "each( k )" is for what a scene does over time, "stop()" takes it down.
function M.run( names, known, play, each, stop )
	-- Pictures only compare if they were taken the same way.
	local signature = table.concat( { display.pixelWidth, display.pixelHeight, ( "%.4f" ):format( display.contentScaleX ), table.concat( names, "," ) }, "|" )
	local function haveOpenGL() return readFile( "gl.txt" ) == signature end

	local i, k, frame, group = 1, 0, nil, nil
	local started = system.getTimer()
	print( "Chup bang " .. LABEL[BACKEND] )

	local function done()
		print( ( "Xong %s: %d canh, %.1f giay" ):format( LABEL[BACKEND], #names, ( system.getTimer() - started ) / 1000 ) )
		writeFile( BACKEND .. ".txt", signature )
		if BACKEND == "gl" then
			local asked = readFile( "asked.txt" ) == "yes"; writeFile( "asked.txt", "" )
			if asked then message( "Vulkan không khởi động được", "Engine đã tự lùi về OpenGL. Xem log để biết lý do." )
			elseif switchTo( "wantVulkan" ) then writeFile( "asked.txt", "yes" ); message( "Xong OpenGL, giờ tới Vulkan", "Nếu Simulator hỏi có chạy lại không, bấm OK.", "Nếu không có gì xảy ra, bấm Ctrl+R." )
			else message( "Đã chụp xong bằng OpenGL" ) end
		elseif haveOpenGL() then
			writeFile( "asked.txt", "" )
			local list = {}
			-- First see if counting works: a picture is the same as itself, and not the same as the next one.
			list[1] = { shot( "gl", 1 ), shot( "gl", 1 ) }; list[2] = { shot( "gl", 1 ), shot( "gl", 2 ) }
			for n = 1, #names do list[n+2] = { shot( "gl", n ), shot( "vk", n ) } end
			local text = label( nil, "", 30, 420, 30 )
			count( list, function( n, all ) text.text = "So ảnh " .. n .. " / " .. all end, function( counts, total )
				text:removeSelf()
				if counts then
					local same, other = table.remove( counts, 1 ), table.remove( counts, 1 )
					if same ~= 0 or other == 0 then print( "Khong dem duoc pixel", same, other ); counts = nil end
				end
				finish( names, known, counts, total )
			end )
		elseif switchTo( "gl" ) then message( "Chưa có ảnh OpenGL để so", "Đang quay lại chụp bằng OpenGL trước.", "Nếu Simulator hỏi, bấm OK. Nếu không có gì xảy ra, bấm Ctrl+R." )
		else message( "Đã chụp xong bằng Vulkan" ) end
	end

	local function tick()
		if k == 0 then
			if not names[i] then Runtime:removeEventListener( "enterFrame", tick ); return done() end
			frame = display.newGroup(); group = play( i ); frame:insert( group )
			-- Two dark dots so that every picture spans the whole content area.
			for _, p in ipairs{ { 0.5, 0.5 }, { W - 0.5, H - 0.5 } } do display.newRect( frame, p[1], p[2], 1, 1 ):setFillColor( 0 ) end
		end
		each( k ); k = k + 1
		if k == HOLD then
			frame.xScale, frame.yScale = display.contentScaleX, display.contentScaleY -- one pixel per content unit
			display.save( frame, { filename = shot( BACKEND, i ), baseDir = DOCS, backgroundColor = { 0, 0, 0, 1 } } )
			stop(); frame:removeSelf(); i, k = i + 1, 0
		end
	end
	Runtime:addEventListener( "enterFrame", tick )
end

return M
