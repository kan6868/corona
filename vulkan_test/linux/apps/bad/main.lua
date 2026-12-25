MAXN=12
graphics.defineEffect{ category = "filter", group = "t", name = "bad", fragment = "P_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { return nonsense( uv ); }" }
graphics.defineEffect{ category = "filter", group = "t", name = "ext", fragment = "#extension GL_OES_standard_derivatives : enable\nP_COLOR vec4 FragmentKernel( P_UV vec2 uv ) { return vec4( fwidth( uv ) * 50.0, 0.5, 1.0 ); }" }
for i, e in ipairs{ "bad", "ext" } do local o = display.newImageRect( "a.png", 100, 100 ); o.x, o.y = i * 150 + 0.2, 200.3; o.fill.effect = "filter.t." .. e end
display.newRect( 320.2, 500.3, 100, 100 )
Runtime:addEventListener( "resize", function() print( "RESIZE", display.contentWidth, display.contentHeight, display.pixelWidth, display.pixelHeight ) end )
local n = 0; Runtime:addEventListener( "enterFrame", function() n = n + 1; if n > ( MAXN or 12 ) then os.exit( 0 ) end end )
