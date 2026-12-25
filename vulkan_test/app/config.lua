-- backend.txt next to this file says what to render with. autotest.lua writes it, to go from OpenGL to Vulkan by itself.
-- In a packaged app there is no such file, then this is Vulkan. Android goes by build.settings instead.
local dir = debug and debug.getinfo( 1, "S" ).source:match( "^@(.*[\\/])" )
local backend = "wantVulkan"

if dir then
	local file = io.open( dir .. "backend.txt", "r" )
	backend = file and file:read( "*l" ) or "gl"
	if file then file:close() end
end

application = { content = { width=640, height=960, scale="letterbox", fps=60 }, backend = backend }
