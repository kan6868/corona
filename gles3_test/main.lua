-- Checks what OpenGL ES 3 / WebGL 2 touched: shaders with extensions, and instancing.
-- Every row draws the same picture twice: with the feature on the left, by plain means on the right. The colors of both are
-- then read back from the screen and compared. Results are shown on screen and printed as "GLES3 ...".
display.setStatusBar( display.HiddenStatusBar )
display.setDefault( "isShaderCompilerVerbose", true )

local LEFT, RIGHT, TOP, ROW = 300, 470, 112, 66 -- content units
local COLUMNS, LINES, CW, CH = 8, 2, 20, 28     -- a picture is 8 x 2 blocks of 20 x 28
local W, H = COLUMNS * CW, LINES * CH
local TOLERANCE = 12 / 255

local tests = {}
local function test( name, feature, plain ) tests[#tests+1] = { name = name, feature = feature, plain = plain } end

local function text( s, x, y, size, r, g, b )
	local o = display.newText{ text = s, x = x, y = y, font = native.systemFont, fontSize = size }
	o.anchorX = 0; o:setFillColor( r or 1, g or 1, b or 1 ); return o
end

-- Raised by anything that did not even get to draw.
local problem
local serial = 0
local function effect( object, params )
	serial = serial + 1
	params.category, params.group, params.name = "filter", "gles3", "e" .. serial
	graphics.defineEffect( params )
	object.fill.effect = "filter.gles3." .. params.name
	if not object.fill.effect then problem = "không tạo được hiệu ứng" end
end

local function picture( x, y ) -- x, y: top left
	local o = display.newRect( x + W / 2, y + H / 2, W, H ); o.fill = { type = "image", filename = "blocks.png" }; return o
end
local function filtered( fragment, vertex, masked ) return function( x, y )
	local o = picture( x, y ); effect( o, { fragment = fragment, vertex = vertex } )
	if masked then o:setMask( graphics.newMask( "mask.png" ) ) end
	return o
end end

----------------------------------------------------------------------------------------------------------------------------
-- Shaders. Extensions are an OpenGL ES thing, on desktops these functions are just there.

local DERIVATIVES = "#ifdef GL_ES\n#extension GL_OES_standard_derivatives : enable\n#endif\n"
local function kernel( body ) return "P_COLOR vec4 FragmentKernel( P_UV vec2 uv )\n{\n" .. body .. "\n}" end

test( "Đạo hàm (fwidth, dFdx)",
	filtered( DERIVATIVES .. "varying P_DEFAULT vec2 v_p;\n" .. kernel( [[
	P_DEFAULT float a = dFdx( v_p.x * 3.0 ) / dFdx( v_p.x ), b = fwidth( v_p.y ) / fwidth( v_p.y * 2.0 );
	return vec4( a / 4.0, b, 0.25, 1.0 ) * texture2D( CoronaSampler0, uv );]] ), "varying P_DEFAULT vec2 v_p;\nP_POSITION vec2 VertexKernel( P_POSITION vec2 p ) { v_p = CoronaTexCoord * 100.0; return p; }" ),
	filtered( kernel( "return vec4( 0.75, 0.5, 0.25, 1.0 ) * texture2D( CoronaSampler0, uv );" ) ) )

test( "Đạo hàm, khai báo trong #ifdef",
	filtered( "#ifdef GL_OES_standard_derivatives\n  #  extension GL_OES_standard_derivatives : enable\n#endif\n" .. kernel( [[
#if defined( GL_OES_standard_derivatives ) || !defined( GL_ES )
	return texture2D( CoronaSampler0, uv ) * step( 0.0, fwidth( uv.x ) );
#else
	return vec4( 1.0, 0.0, 1.0, 1.0 );
#endif]] ) ),
	filtered( kernel( "return texture2D( CoronaSampler0, uv );" ) ) )

test( "texture2DLodEXT, GradEXT",
	filtered( "#if defined( GL_ES ) && defined( GL_EXT_shader_texture_lod )\n#extension GL_EXT_shader_texture_lod : enable\n#define HAS_LOD\n#endif\n" .. kernel( [[
#ifdef HAS_LOD
	return texture2DLodEXT( CoronaSampler0, uv, 0.0 ) * 0.5 + texture2DGradEXT( CoronaSampler0, uv, vec2( 0.001 ), vec2( 0.001 ) ) * 0.5;
#else
	return texture2D( CoronaSampler0, uv );
#endif]] ) ),
	filtered( kernel( "return texture2D( CoronaSampler0, uv );" ) ) )

-- "sample" and the like are taken on some desktops.
local ES = system.getInfo( "environment" ) ~= "simulator"
local function names( prefix, head ) return ( head .. [[
P_UV float $round( P_UV float x ) { return floor( x + 0.5 ); }
P_UV mat2 $inverse( P_UV mat2 m ) { return m; }
P_UV vec2 $trunc( P_UV vec2 v ) { return floor( v ) + 0.5; }
P_COLOR vec4 FragmentKernel( P_UV vec2 uv )
{
	P_COLOR vec4 $texture = texture2D( CoronaSampler0, uv );
	P_COLOR vec4 $sample = texture2D( CoronaSampler0, vec2( 1.0 - uv.x, uv.y ) );
	P_UV float $smooth = $round( uv.x ) * 0.5;
	return mix( $texture, $sample, $smooth ) * $inverse( mat2( 1.0 ) )[0].x * $trunc( uv ).x * 2.0;
}]] ):gsub( "%$", prefix ) end
test( "Tên trùng: round, sample, texture...",
	filtered( names( ES and "" or "my_", DERIVATIVES ), nil ), filtered( names( "my_", "" ), nil ) )

local VERTEX = "varying P_UV vec2 v_uv;\nP_POSITION vec2 VertexKernel( P_POSITION vec2 p ) { v_uv = vec2( 1.0 - CoronaTexCoord.x, CoronaTexCoord.y ); return p; }"
local VARYING = "varying P_UV vec2 v_uv;\n" .. kernel( "return texture2D( CoronaSampler0, v_uv );" )
test( "varying từ vertex shader", filtered( DERIVATIVES .. VARYING, VERTEX ), filtered( VARYING, VERTEX ) )

test( "Hiệu ứng cùng mask",
	filtered( DERIVATIVES .. kernel( "return texture2D( CoronaSampler0, uv ) * step( 0.0, fwidth( uv.x ) );" ), nil, true ),
	filtered( kernel( "return texture2D( CoronaSampler0, uv );" ), nil, true ) )

----------------------------------------------------------------------------------------------------------------------------
-- Instancing

local support = system.getInfo( "instancingSupport" )
if type( support ) ~= "table" then support = { vertexReplication = "none" } end
local hasInstances, hasID = support.vertexReplication == "multiInstance", support.vertexReplication == "multiInstance" and support.hasInstanceID

local COUNT, S = COLUMNS * LINES, 14
local function place( i ) return ( i % COLUMNS ) * CW + CW / 2, math.floor( i / COLUMNS ) * CH + CH / 2 end
local function tint( i ) return i / ( COUNT - 1 ), 1 - i / ( COUNT - 1 ), 0.5 end

local function block( x, y ) return display.newRect( x, y, S, S ) end
local function indexed( x, y )
	local s = S / 2
	return display.newMesh{ x = x, y = y, mode = "indexed", vertices = { -s,-s, s,-s, s,s, -s,s }, uvs = { 0,0, 1,0, 1,1, 0,1 }, indices = { 1,2,3, 1,3,4 } }
end

local COLOR = "varying P_COLOR vec3 v_color;\n" .. kernel( "return vec4( v_color, 1.0 );" )
local BY_VALUE = "varying P_COLOR vec3 v_color;\nP_POSITION vec2 VertexKernel( P_POSITION vec2 p ) { v_color = a_tint; return p + a_shift; }"
local BY_ID = [[
varying P_COLOR vec3 v_color;
P_POSITION vec2 VertexKernel( P_POSITION vec2 p )
{
	P_DEFAULT float i = CoronaInstanceFloat, row = floor( ( i + 0.5 ) / 8.0 );
	v_color = vec3( i / 15.0, 1.0 - i / 15.0, 0.5 );
	return p + vec2( ( i - row * 8.0 ) * 20.0, row * 28.0 );
}]]

if hasInstances then graphics.defineVertexExtension{ name = "gles3Values", { name = "shift", type = "float", componentCount = 2, instanced = true }, { name = "tint", type = "float", componentCount = 3, instanced = true } } end
if hasID then graphics.defineVertexExtension{ name = "gles3ID", instanceByID = true, { name = "unused", type = "float" } } end
if hasInstances then graphics.defineVertexExtension{ name = "gles3Vertex", { name = "move", type = "float", componentCount = 2 } } end

local function instanced( new, extension, vertex, fragment ) return function( x, y )
	local x0, y0 = place( 0 )
	local o = new( x + x0, y + y0 )
	o.fillExtension = extension; effect( o, { vertexExtension = extension, vertex = vertex, fragment = fragment or COLOR } )
	local data = o.fillExtendedData
	if not data then problem = "không có fillExtendedData"; return o end
	data.instances = COUNT
	if extension == "gles3Values" then for i = 0, COUNT - 1 do
		local px, py = place( i ); data:setAttributeValue( i + 1, "shift", px - x0, py - y0 ); data:setAttributeValue( i + 1, "tint", tint( i ) )
	end end
	return o
end end
local function separate( x, y ) for i = 0, COUNT - 1 do local px, py = place( i ); block( x + px, y + py ):setFillColor( tint( i ) ) end end

test( "Instance, hình chữ nhật", hasInstances and instanced( block, "gles3Values", BY_VALUE ), separate )
test( "Instance, mesh có chỉ số", hasInstances and instanced( indexed, "gles3Values", BY_VALUE ), separate )
test( "Instance và đạo hàm", hasInstances and instanced( indexed, "gles3Values", BY_VALUE, DERIVATIVES .. "varying P_COLOR vec3 v_color;\n" .. kernel( "return vec4( v_color * step( 0.0, fwidth( uv.x ) ), 1.0 );" ) ), separate )
test( "Instance theo ID", hasID and instanced( block, "gles3ID", BY_ID ), separate )
test( "Instance theo ID, mesh", hasID and instanced( indexed, "gles3ID", BY_ID ), separate )

-- What an extended mesh leaves behind must not get in the way of others, even once it is gone. This runs by itself after the
-- rest, with the other instances hidden, since those may happen to clean up.
local function addLeftover()
	local o = indexed( 60, 930 )
	o.fillExtension = "gles3Vertex"
	effect( o, { vertexExtension = "gles3Vertex", vertex = "P_POSITION vec2 VertexKernel( P_POSITION vec2 p ) { return p + a_move; }", fragment = kernel( "return vec4( 0.2, 0.2, 0.25, 1.0 );" ) } )
	for i = 1, 4 do o.fillExtendedData:setAttributeValue( i, "move", i, i ) end
	return o
end
test( "Vẽ tiếp sau khi xóa mesh", hasInstances and picture, picture )

----------------------------------------------------------------------------------------------------------------------------

display.newRect( 320, 480, 640, 1600 ):setFillColor( 0.09, 0.1, 0.12 )
local title = text( "Đang thử...", 20, 30, 30 )
local version = tostring( system.getInfo( "GL_VERSION" ) )
text( version:sub( 1, 58 ), 20, 64, 16, 0.65, 0.68, 0.73 )
text( "Dùng tính năng", LEFT, 92, 16, 0.65, 0.68, 0.73 ); text( "Mẫu", RIGHT, 92, 16, 0.65, 0.68, 0.73 )
print( "GLES3 " .. version .. ", instancing " .. support.vertexReplication .. ", ID " .. tostring( support.hasInstanceID ) )

for i, t in ipairs( tests ) do
	t.y = TOP + ( i - 1 ) * ROW
	text( t.name, 20, t.y + 16, 16 )
	if t.feature then
		problem = nil
		local ok, err = pcall( t.feature, LEFT, t.y )
		if ok then t.object = err end
		t.problem = problem or not ok and tostring( err ) or nil
		t.plain( RIGHT, t.y )
	end
end
local function finish()
	local failed, skipped = 0, 0
	for _, t in ipairs( tests ) do
		local line, r, g, b
		if not t.feature then skipped = skipped + 1; line, r, g, b = "BỎ QUA: máy không hỗ trợ", 0.85, 0.7, 0.35
		elseif t.problem or t.got < 2 * COUNT or t.off > 0 then
			failed = failed + 1; r, g, b = 1, 0.48, 0.45
			line = "LỖI: " .. ( t.problem or t.got < 2 * COUNT and "không đọc được màu" or ( "%d/%d điểm sai màu" ):format( t.off, COUNT ) )
		else line, r, g, b = "ĐẠT", 0.5, 0.9, 0.53 end
		text( line, 20, t.y + 40, 16, r, g, b )
		print( ( "GLES3 %-38s %s" ):format( t.name, line ) )
	end
	title.text = failed > 0 and failed .. " mục LỖI" or skipped > 0 and ( "Đạt %d, bỏ qua %d" ):format( #tests - skipped, skipped ) or "Đạt cả " .. #tests .. " mục"
	if failed > 0 then title:setFillColor( 1, 0.48, 0.45 ) else title:setFillColor( 0.5, 0.9, 0.53 ) end
	print( "GLES3 KET QUA: " .. title.text )
end

local frame, current = 0, 1
-- Compares left and right. Given a table that is still empty, it notes the colors; given that table again, both sides have to
-- be as they were too, or else losing both of them would go unnoticed.
local function compare( t, before )
	t.got, t.off = 0, 0
	local isNew = before and #before == 0
	local function differs( a, b ) return math.max( math.abs( a.r - b.r ), math.abs( a.g - b.g ), math.abs( a.b - b.b ) ) > TOLERANCE end
	for i = 0, COUNT - 1 do
		local px, py = place( i ); local first
		local function sampled( e )
			t.got = t.got + 1
			if not first then first = e; return end
			local old = before and not isNew and before[i+1]
			if differs( first, e ) or old and differs( old, e ) then t.off = t.off + 1 end
			if isNew then before[i+1] = { r = e.r, g = e.g, b = e.b } end
		end
		display.colorSample( LEFT + px, t.y + py, sampled ); display.colorSample( RIGHT + px, t.y + py, sampled )
	end
end
local leftover, waited
local function tick()
	frame = frame + 1
	if frame < 30 or frame % 3 > 0 then return end
	while tests[current] and not tests[current].feature do current = current + 1 end
	local t = tests[current]
	if t and t == tests[#tests] then
		waited = ( waited or 0 ) + 1
		if waited == 1 then t.before = {}; compare( t, t.before )
		elseif waited == 3 then
			for _, other in ipairs( tests ) do if other ~= t and other.object then other.object.isVisible = false end end
		elseif waited == 5 then leftover = addLeftover()
		elseif waited == 8 then leftover:removeSelf()
		elseif waited == 11 then compare( t, t.before )
		elseif waited == 14 then
			for _, other in ipairs( tests ) do if other.object then other.object.isVisible = true end end
			current = current + 1
		end
		return
	end
	if t then compare( t ); current = current + 1; return end
	Runtime:removeEventListener( "enterFrame", tick ); finish()
end
Runtime:addEventListener( "enterFrame", tick )
