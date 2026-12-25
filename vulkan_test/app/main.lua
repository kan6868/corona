-- One scene per feature. By default autotest.lua takes a picture of each with OpenGL and Vulkan, and compares them.
-- Set VIEW to true to look at the scenes one by one instead, over and over. linux/run.sh sets SEED, and takes its own pictures.
local VIEW = false
display.setStatusBar( display.HiddenStatusBar )
local HOLD = SEED and 6 or 120 -- frames
local scenes, names = {}, {}
local function scene( name, f ) scenes[#scenes+1] = f; names[#names+1] = name end
local G
local function img( p, x, y, w, h ) local o = display.newImageRect( G, "" .. p, w or 128, h or 128 ); o.x, o.y = x + 0.23, y + 0.31; return o end
local function rect( x, y, w, h, r, g, b, a ) local o = display.newRect( G, x + 0.23, y + 0.31, w, h ); if r then o:setFillColor( r, g, b, a or 1 ) end; return o end

scene( "images", function() img( "a.png", 100, 100 ); img( "b.png", 300, 100, 101, 75 ); img( "c.jpg", 500, 100, 192, 144 ); local o = img( "a.png", 100, 300, 200, 90 ); o.rotation = 30; o.alpha = 0.6; o:setFillColor( 1, 0.5, 0.2 )
	o = img( "b.png", 350, 300, 202, 150 ); o.xScale = -1; o = img( "b.png", 350, 600, 33, 200 ); o.path.x1 = 40; o.path.y3 = -50 end )
scene( "masks", function() for i = 1, 4 do local o = img( "a.png", 100 + i * 100, 100 + i * 60 ); o:setMask( graphics.newMask( i % 2 == 0 and "mask1.png" or "mask2.png" ) ); o.maskX = i * 5; o.maskRotation = i * 20; o.maskScaleX = 0.5 + i / 4 end end )
scene( "masks nested", function()
	local g1, g2 = display.newGroup(), display.newGroup(); G:insert( g1 ); g1:insert( g2 ); g1.x, g1.y = 300.23, 300.31
	g1:setMask( graphics.newMask( "mask1.png" ) ); g1.maskScaleX, g1.maskScaleY = 4, 4; g2:setMask( graphics.newMask( "mask2.png" ) ); g2.maskScaleX, g2.maskScaleY = 5, 3; g2.x = 30
	for i = 1, 5 do local r = display.newRect( g2, i * 60 - 180, 0, 50, 400 ); r:setFillColor( i / 5, 1 - i / 5, 0.5 ); if i % 2 == 0 then r:setMask( graphics.newMask( "mask1.png" ) ); r.maskScaleY = 2 end end
	local r = display.newRect( g1, 0, 100, 400, 30 ); r:setFillColor( 1, 1, 0 ) end )
scene( "containers", function() for i = 1, 3 do local c = display.newContainer( G, 150, 260 ); c.x, c.y = i * 180 - 60 + 0.23, 200.31; c.rotation = i * 12
	local r = display.newRect( c, 20, 30, 200, 120 ); r:setFillColor( 0.3 * i, 1, 0.4 ); local d = display.newContainer( c, 60 + i * 20, 90 ); d.x, d.y = 10 * i, 40; d.rotation = 20 * i
	local q = display.newRect( d, 10, 5, 90, 200 ); q:setFillColor( 1, 0.3 * i, 0 ); local e = display.newContainer( d, 30, 60 ); e.x = i * 7; local z = display.newRect( e, 0, 0, 100, 20 ); z:setFillColor( 0, 0, 1 )
	local t = display.newCircle( c, -40, -60, 40 ); t:setFillColor( 1, 0, 1, 0.5 ) end end )
scene( "blend", function() rect( 320, 300, 600, 500, 0.4, 0.3, 0.6 )
	local m = { "normal", "add", "screen", "multiply", "alphaBlend" == 0 and "" or "normal" }
	for i = 1, 4 do local o = img( "a.png", i * 130 - 20, 150 ); o.blendMode = m[i]; o = rect( i * 130, 260, 90, 60, 0.7, 0.2, 0.5, 0.6 ); o.blendMode = m[i] end
	local t = { { srcColor = "one", dstColor = "one" }, { srcColor = "dstColor", dstColor = "zero" }, { srcColor = "srcAlpha", srcAlpha = "one", dstColor = "oneMinusSrcAlpha", dstAlpha = "zero" }, { srcColor = "oneMinusDstColor", dstColor = "one" } }
	for i = 1, 4 do local o = img( "a.png", i * 130 - 20, 400 ); o.fill.blendMode = t[i] end
	for i, e in ipairs{ "add", "subtract", "reverseSubtract" } do local o = rect( i * 150, 520, 100, 60, 0.6, 0.5, 0.1, 0.7 ); o.fill.blendEquation = e end end )
scene( "gradients", function() local o = rect( 150, 150, 200, 200 ); o.fill = { type = "gradient", color1 = { 1, 0, 0.4 }, color2 = { 0.2, 0.8, 1, 0.5 }, direction = "down" }
	o = display.newCircle( G, 400.2, 150.3, 90 ); o.fill = { type = "gradient", color1 = { 1, 1, 0.4 }, color2 = { 0.2, 0, 1 }, direction = "right" }; o.strokeWidth = 12; o.stroke = { type = "gradient", color1 = { 1, 0, 0 }, color2 = { 0, 1, 0 }, direction = "up" }
	o = rect( 300, 450, 300, 120 ); o.fill = { type = "gradient", color1 = { 1, 1, 1 }, color2 = { 0, 0, 0 }, direction = 37 } end )
scene( "wraps", function() local k = 0; for _, f in ipairs{ "linear", "nearest" } do for _, w in ipairs{ "clampToEdge", "repeat", "mirroredRepeat" } do display.setDefault( "textureWrapX", w ); display.setDefault( "textureWrapY", w ); display.setDefault( "magTextureFilter", f ); display.setDefault( "minTextureFilter", f )
	local o = rect( 110 + ( k % 3 ) * 205, 130 + math.floor( k / 3 ) * 300, 190, 190 ); o.fill = { type = "image", filename = "b" .. ".png" }; o.fill.scaleX, o.fill.scaleY = 0.4, 0.5; o.fill.x, o.fill.y = 0.13, 0.21; o.fill.rotation = 15; k = k + 1 end end
	display.setDefault( "textureWrapX", "clampToEdge" ); display.setDefault( "textureWrapY", "clampToEdge" ); display.setDefault( "magTextureFilter", "linear" ); display.setDefault( "minTextureFilter", "linear" ) end )
scene( "lines", function() for i = 1, 5 do local l = display.newLine( G, 50 + i * 40, 50, 100 + i * 60, 200, 80 * i, 300, 600, 340 + i * 30 ); l.strokeWidth = i * 2 - 1; l:setStrokeColor( i / 5, 0.5, 1 - i / 5, 0.7 ) end
	local p = display.newPolygon( G, 200.23, 600.31, { 0, -110, 27, -35, 105, -35, 43, 16, 65, 90, 0, 45, -65, 90, -43, 15, -105, -35, -27, -35 } ); p.strokeWidth = 6; p:setStrokeColor( 1, 0.8, 0 ); p.fill = { type = "image", filename = "a.png" }
	local r = display.newRoundedRect( G, 450.23, 600.31, 200, 160, 40 ); r.strokeWidth = 16; r.stroke = { type = "image", filename = "sheet.png" }; r.fill = { 0.2, 0.6, 0.3 } end )
scene( "mesh", function() for i, mode in ipairs{ "triangles", "strip", "fan", "indexed" } do local v, u = { 0,0, 0,100, 50,0, 50,100, 100,0, 100,100 }, { 0,0, 0,1, .5,0, .5,1, 1,0, 1,1 }
	local o = display.newMesh{ parent = G, x = i * 140 - 30 + 0.23, y = 200.31, mode = mode, vertices = v, uvs = u, indices = mode == "indexed" and { 1,2,3, 2,3,4, 3,4,5, 4,5,6 } or nil }; o.fill = { type = "image", filename = "a.png" }; o.path:setVertex( 3, 60, -30 ) end end )
-- An indexed mesh is kept on the GPU, unlike what comes before and after it.
scene( "meshes among other objects", function() for r = 0, 3 do local y = 100.31 + r * 200
	for i = 0, 5 do local x, o = 70.23 + i * 100
		if i % 2 == 1 then o = display.newMesh{ parent = G, x = x, y = y, mode = "indexed", vertices = { -40,-40, 40,-40, 40,40, -40,40 }, indices = { 1,2,3, 1,3,4 } }
		elseif i == 2 then o = display.newCircle( G, x, y, 30 + r * 3 ) else o = display.newRoundedRect( G, x, y, 60, 80, 6 + r * 4 ) end
		if ( i + r ) % 3 == 0 then o.fill = { type = "image", filename = "a.png" } else o:setFillColor( i / 5, 1 - r / 4, 0.5 ) end end end end )
scene( "text", function() for i = 1, 8 do local t = display.newText{ parent = G, text = "Xin chào Solar2D " .. i, x = 320.23, y = i * 60 + 0.31, font = native.systemFont, fontSize = 14 + i * 4 }; t:setFillColor( i / 8, 1, 0.5 ); t.rotation = i end
	local e = display.newEmbossedText( G, "Embossed", 320.23, 620.31, native.systemFontBold, 60 ); e:setFillColor( 0.5 ); local m = display.newText{ parent = G, text = "nhiều dòng chữ tự xuống hàng trong một khung hẹp", x = 320.23, y = 780.31, width = 220, align = "center", fontSize = 26 } end )
scene( "sprites", function() local s = graphics.newImageSheet( "sheet.png", { width = 8, height = 8, numFrames = 64 } ); for i = 1, 20 do local o = display.newImageRect( G, s, i * 3, 60, 60 ); o.x, o.y = ( i % 5 ) * 110 + 80.23, math.floor( i / 5 ) * 110 + 80.31 end
	local o = display.newSprite( G, s, { start = 1, count = 8 } ); o.x, o.y = 300.23, 700.31; o.xScale, o.yScale = 14, 14; o:setFrame( 5 ) end )
scene( "snapshots", function() local s = display.newSnapshot( G, 300, 300 ); s.x, s.y = 200.23, 200.31; s.group:insert( ( function() local r = display.newRect( 0, 0, 100, 100 ); r:setFillColor( 1, 0, 0, 0.7 ); return r end )() ); local c = display.newCircle( 60, 60, 50 ); c:setFillColor( 0, 1, 0, 0.6 ); s.group:insert( c ); s.clearColor = { 0, 0, 1, 0.3 }; s:invalidate(); s.fill.effect = "filter.blurGaussian"
	local q = display.newSnapshot( G, 200, 200 ); q.x, q.y = 480.23, 480.31; local i = display.newImageRect( "a.png", 128, 128 ); q.group:insert( i ); local n = display.newSnapshot( 80, 80 ); local z = display.newRect( 0, 0, 60, 20 ); z:setFillColor( 1, 1, 0 ); n.group:insert( z ); q.group:insert( n ); q.rotation = 25; q:invalidate() end )
scene( "canvas", function() local s = display.newSnapshot( G, 300, 300 ); s.x, s.y = 200.23, 200.31; s.canvasMode = "discard"; scene_f = function( n ) local r = display.newRect( n * 30 - 90, n * 20 - 60, 40, 40 ); r:setFillColor( n / 6, 1, 0.3, 0.8 ); s.canvas:insert( r ); s:invalidate( "canvas" ) end
	local t = graphics.newTexture{ type = "canvas", width = 128, height = 128 }; local r = display.newCircle( 10, 10, 40 ); r:setFillColor( 1, 0.5, 0 ); t:draw( r ); t:setBackground( 0, 0.2, 0.5 ); t:invalidate(); local o = display.newImageRect( G, t.filename, t.baseDir, 256, 256 ); o.x, o.y = 450.23, 600.31 end )
scene( "canvas cache", function() local t = graphics.newTexture{ type = "canvas", width = 128, height = 128 }; local o = display.newImageRect( G, t.filename, t.baseDir, 256, 256 ); o.x, o.y = 320.23, 300.31; scene_f = function( n ) local r = display.newRect( n * 14 - 60, n * 12 - 50, 30, 30 ); r:setFillColor( 1, n / 6, 0 ); t:draw( r ); t:invalidate{ accumulate = true } end end )
scene( "wireframe", function() display.setDrawMode( "wireframe" ); img( "a.png", 200, 200 ); display.newCircle( G, 400.23, 300.31, 80 ); scene_end = function() display.setDrawMode( "default" ) end end )
scene( "background", function() display.setDefault( "background", 0.2, 0.3, 0.5 ); rect( 200, 200, 100, 100, 1, 1, 1, 0.4 ); scene_f = function( n ) if n == 1 then local s = display.captureScreen(); G:insert( s ); s.x, s.y = 420.23, 500.31; s.xScale, s.yScale = 0.3 * display.contentScaleX, 0.3 * display.contentScaleY end end; scene_end = function() display.setDefault( "background", 0, 0, 0 ) end end )
local EFFECTS = "composite.add composite.average composite.colorBurn composite.colorDodge composite.color composite.darken composite.difference composite.exclusion composite.glow composite.hardLight composite.hardMix composite.hue composite.lighten composite.linearLight composite.luminosity composite.multiply composite.negation composite.normalMapWith1DirLight composite.normalMapWith1PointLight composite.overlay composite.phoenix composite.pinLight composite.reflect composite.saturation composite.screen composite.softLight composite.subtract composite.vividLight composite.yuv420f filter.bloom filter.blurGaussianLinear filter.blurGaussian filter.blurHorizontal filter.blurLinearHorizontal filter.blurLinearVertical filter.blurVertical filter.blur filter.brightness filter.bulge filter.chromaKey filter.colorChannelOffset filter.colorMatrix filter.colorPolynomial filter.color filter.contrast filter.crosshatch filter.crystallize filter.desaturate filter.dissolve filter.duotone filter.emboss filter.exposure filter.frostedGlass filter.grayscale filter.hue filter.invert filter.iris filter.levels filter.linearWipe filter.median filter.monotone filter.opTile filter.pixelate filter.polkaDots filter.posterize filter.radialWipe filter.saturate filter.sepia filter.sharpenLuminance filter.sobel filter.step filter.straighten filter.swirl filter.vignetteMask filter.vignette filter.water filter.woodCut filter.zoomBlur generator.checkerboard generator.lenticularHalo generator.linearGradient generator.perlinNoise generator.radialGradient generator.stripes generator.sunbeams "
local UNSTEADY = { "filter.scatter", "filter.wobble", "generator.marchingAnts", "generator.random" } -- go by the time, or are noise
local list = {}
for e in EFFECTS:gmatch( "%S+" ) do list[#list+1] = e end
local function fx( name, list, i ) scene( name, function() for k = 0, 5 do local e = list[i+k]; if e then
	local o = rect( 170 + ( k % 2 ) * 300, 160 + math.floor( k / 2 ) * 300, 256, 256 )
	if e:find( "composite" ) then o.fill = { type = "composite", paint1 = { type = "image", filename = "a.png" }, paint2 = { type = "image", filename = e:find( "normalMap" ) and "n.png" or "b.png" } } else o.fill = { type = "image", filename = k % 2 == 0 and "a.png" or "b.png" } end
	o.fill.effect = e; if e == "filter.crosshatch" then o.fill.effect.grain = 9 end; if not o.fill.effect then print( "NOFX", e ) end end end end ) end
for i = 1, #list, 6 do fx( "fx " .. list[i], list, i ) end
fx( "fx time and noise", UNSTEADY, 1 )
-- custom effects
local function def( t ) graphics.defineEffect( t ); return t.category .. "." .. t.group .. "." .. t.name end
local U = {}
local function ufx( name, types )
	local decl, sum = "", "P_COLOR vec4 c = texture2D( CoronaSampler0, uv );"
	local ud = {}
	for i, ty in ipairs( types ) do local n = i - 1
		decl = decl .. "uniform P_DEFAULT " .. ty .. " u_UserData" .. n .. ";\n"
		local count = ( { float = 1, vec2 = 2, vec3 = 3, vec4 = 4, mat3 = 9, mat4 = 16 } )[ty]
		local def = {}; for k = 1, count do def[k] = ( ( k * 7 + i * 3 ) % 10 ) / 10 end
		ud[i] = { name = "p" .. n, type = ty == "float" and "scalar" or ty, index = n, default = count == 1 and def[1] or def }
		local u = "u_UserData" .. n
		sum = sum .. ( ty == "float" and "c.r += " .. u .. " * 0.5;" or ty == "vec2" and "c.rg = mix( c.rg, " .. u .. ", uv );" or ty == "vec3" and "c.rgb = mix( c.rgb, " .. u .. ", uv.x );" or ty == "vec4" and "c = mix( c, " .. u .. ", uv.y );" or ty == "mat3" and "c.rgb = mix( c.rgb, " .. u .. " * vec3( uv, 0.5 ), 0.5 );" or "c = mix( c, " .. u .. " * vec4( uv, 0.3, 0.5 ), 0.5 );" )
	end
	U[#U+1] = def{ category = "filter", group = "test", name = name, uniformData = ud, fragment = decl .. "P_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { " .. sum .. " return CoronaColorScale( c ); }" }
end
ufx( "f", { "float" } ); ufx( "v2", { "vec2" } ); ufx( "v3", { "vec3" } ); ufx( "v4", { "vec4" } ); ufx( "m3", { "mat3" } ); ufx( "m4", { "mat4" } )
ufx( "fv2v3v4", { "float", "vec2", "vec3", "vec4" } ); ufx( "v3f", { "vec3", "float" } ); ufx( "v2v2", { "vec2", "vec2", "vec3" } ); ufx( "m4v4", { "mat4", "vec4", "vec4", "float" } ); ufx( "m4m4", { "mat4", "mat4" } ); ufx( "m4x4", { "mat4", "mat4", "mat4", "mat4" } )
ufx( "m3m3", { "mat3", "mat3", "mat3" } ); ufx( "m4m4m3", { "mat4", "mat4", "mat3" } ); ufx( "m4m4v2v2", { "mat4", "mat4", "vec2", "vec2" } ); ufx( "m4m4v4f", { "mat4", "mat4", "vec4", "float" } ); ufx( "m4m4v4v2", { "mat4", "mat4", "vec4", "vec2" } ); ufx( "m4m4m4f", { "mat4", "mat4", "mat4", "float" } )
for i = 1, #U, 6 do scene( "uniforms " .. i, function() for k = 0, 5 do local e = U[i+k]; if e then for j = 0, 1 do local o = rect( 170 + ( k % 2 ) * 300 + j * 100, 160 + math.floor( k / 2 ) * 300, 90, 250 ); o.fill = { type = "image", filename = "a.png" }; o.fill.effect = e; if not o.fill.effect then print( "NOFX", e ) elseif j == 1 then local p = o.fill.effect; if type( p.p0 ) == "number" then p.p0 = 0.9 elseif #p.p0 > 0 then local v = p.p0; for q = 1, #v do v[q] = 1 - v[q] end; p.p0 = v end end end end end end ) end
local cust = {
	def{ category = "filter", group = "test", name = "vary", vertexData = { { name = "a", default = 0.3, index = 0 }, { name = "b", default = 20, index = 1 } }, vertex = "varying P_UV vec2 w; varying P_POSITION float q; P_POSITION vec2 VertexKernel( P_POSITION vec2 p ) { w = CoronaTexCoord.yx; q = p.x / 640.0; p.y += CoronaVertexUserData.y * sin( CoronaTexCoord.x * 3.0 ); return p; }", fragment = "varying P_UV vec2 w; varying P_POSITION float q; P_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { return CoronaColorScale( mix( texture2D( CoronaSampler0, uv ), vec4( w, q, 1.0 ), CoronaVertexUserData.x ) ); }" },
	def{ category = "filter", group = "test", name = "coord", fragment = "P_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { return vec4( fract( gl_FragCoord.x / 64.0 ), fract( gl_FragCoord.y / 100.0 ), uv.x, 1.0 ); }" },
	def{ category = "filter", group = "test", name = "texel", fragment = "P_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { P_COLOR vec4 c = texture2D( CoronaSampler0, uv + CoronaTexelSize.zw * 3.0 ); c.rg = abs( c.rg - texture2D( CoronaSampler0, uv - CoronaTexelSize.xy * 2.0 ).rg ) * 3.0; c.b = CoronaContentScale.x * 0.5; return CoronaColorScale( c ); }" },
	def{ category = "composite", group = "test", name = "two", fragment = "P_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { return CoronaColorScale( mix( texture2D( CoronaSampler0, uv ), texture2D( CoronaSampler1, uv ), uv.x ) ); }" },
	def{ category = "generator", group = "test", name = "gen", fragment = "P_RANDOM float r( P_UV vec2 p ) { return fract( sin( dot( p, vec2( 12.9898, 78.233 ) ) ) * 43758.5453 ); }\nP_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { P_UV vec2 g = floor( uv * 8.0 ) / 8.0; return CoronaColorScale( vec4( g, g.x * g.y, 1.0 ) ); }" },
	def{ category = "filter", group = "test", name = "graph", graph = { nodes = { h = { effect = "filter.blurHorizontal", input1 = "paint1" }, v = { effect = "filter.blurVertical", input1 = "h" }, i = { effect = "filter.invert", input1 = "v" } }, output = "i" } },
}
scene( "custom", function() for k = 0, 5 do local e = cust[k+1]; local o = rect( 170 + ( k % 2 ) * 300, 160 + math.floor( k / 2 ) * 300, 256, 200 ); if e:find( "composite" ) then o.fill = { type = "composite", paint1 = { type = "image", filename = "a.png" }, paint2 = { type = "image", filename = "b.png" } } else o.fill = { type = "image", filename = "a.png" } end; o.fill.effect = e; if not o.fill.effect then print( "NOFX", e ) end end end )
scene( "effect in mask", function() local g = display.newGroup(); G:insert( g ); g.x, g.y = 320.23, 400.31; g:setMask( graphics.newMask( "mask1.png" ) ); g.maskScaleX, g.maskScaleY = 4, 4; for i = 1, 4 do local o = display.newRect( g, i * 100 - 250, 0, 90, 300 ); o.fill = { type = "image", filename = "a.png" }; o.fill.effect = ( { U[7], cust[1], "filter.sepia", U[10] } )[i] end end )
scene( "emitter", function() math.randomseed( 5 ); local e = display.newEmitter{ textureFileName = "a.png", maxParticles = 40, angle = -90, angleVariance = 40, speed = 100, speedVariance = 30, emitterType = 0, startParticleSize = 40, finishParticleSize = 10, startColorRed = 1, startColorGreen = 0.5, startColorAlpha = 1, finishColorBlue = 1, finishColorAlpha = 0.2, particleLifespan = 0.5, blendFuncSource = 770, blendFuncDestination = 1, duration = -1, configName = "x", radialAcceleration = 0, gravityy = 0, gravityx = 0, rotatePerSecond = 0, sourcePositionVariancex = 0, sourcePositionVariancey = 0 }; e.x, e.y = 320.2, 500.3; G:insert( e ) end )

scene( "capture", function() rect( 160, 160, 200, 200, 0.2, 0.9, 0.4 ); img( "a.png", 200, 200 ); local x = display.newGroup(); G:insert( x ); scene_f = function( n ) if n == 2 then local c = display.captureBounds( { xMin = 60, yMin = 60, xMax = 320, yMax = 300 } ); x:insert( c ); c.x, c.y = 420.23, 500.31; c:setFillColor( 1, 0.8, 1 )
	local d = display.capture( G, { saveToPhotoLibrary = false } ); x:insert( d ); d.x, d.y = 170.23, 700.31; d.xScale, d.yScale = 0.5, 0.5; display.save( G, { filename = "save.png", captureOffscreenArea = true } ); display.save( G, { filename = "save.jpg" } )
	local s = display.captureScreen(); x:insert( s ); s.x, s.y = 550.23, 200.31; s.xScale, s.yScale = 0.2, 0.2 end end end )
local function start( i )
	scene_f, scene_end = nil, nil
	G = display.newGroup()
	print( "SCENE", i, names[i] )
	local ok, err = pcall( scenes[i] ); if not ok then print( "FAIL", names[i], err ) end
	return G
end
local function each( k ) if scene_f then local ok, err = pcall( scene_f, k ); if not ok then print( "FAIL", err ) end end end
local function stop() if scene_end then scene_end() end; if G then G:removeSelf(); G = nil end end

if not SEED and not VIEW then
	-- These do not match to the pixel between two runs, or between OpenGL and Vulkan, and are not expected to.
	require( "autotest" ).run( names, { [ "wireframe" ] = "đường 1 pixel", [ "fx time and noise" ] = "theo thời gian", [ "emitter" ] = "theo thời gian" }, start, each, stop )
	return
end

local n = 0
Runtime:addEventListener( "enterFrame", function()
	if SEED and n >= HOLD * ( #scenes - 1 ) + 4 and n < HOLD * ( #scenes - 1 ) + 24 then n = HOLD * ( #scenes - 1 ) + 4; WAIT = ( WAIT or 0 ) + 1; if WAIT > 20 then n = HOLD * #scenes end end
	local s, k = math.floor( n / HOLD ) + 1, n % HOLD
	if k == 0 then
		stop()
		if not scenes[s] then
			if SEED then io.stdout:flush(); os.exit( 0 ) end
			n, s = 0, 1
		end
		start( s )
		if not SEED then display.newText( G, s .. ". " .. names[s], 320, 940, native.systemFont, 22 ) end
	end
	each( k )
	n = n + 1
end )
