-- Checks both sample plugins and shows the results.
-- Every check is printed to the browser's console as well.

local lines, failures = {}, 0

local function check( name, ok, details )
	if not ok then failures = failures + 1 end
	local text = ( ok and "OK    " or "FAIL  " ) .. name .. ( details and ( "  " .. tostring( details ) ) or "" )
	lines[#lines+1] = text
	print( text )
end

local ok, samplec = pcall( require, "plugin.samplec" )
check( "require plugin.samplec", ok, not ok and samplec )
if ok then
	check( "number", samplec.add( 2, 40.5 ) == 42.5 )
	check( "snprintf", samplec.format( "pi", math.pi ) == "pi = 3.142" )
	local success, message = pcall( samplec.fail, "expected" )
	check( "Lua error from C", not success and message:find( "samplec: expected", 1, true ) ~= nil, message )
	local received
	samplec.call( function( event ) received = event.message end )
	check( "Lua listener called from C", received == "hello from C" )
	success, message = pcall( samplec.call, function() error( "thrown in listener" ) end )
	check( "error in listener doesn't break the plugin", samplec.add( 1, 1 ) == 2 )
	check( "same table on second require", require( "plugin.samplec" ) == samplec )
end

local ok, samplecpp = pcall( require, "plugin.samplecpp" )
check( "require plugin.samplecpp", ok, not ok and samplecpp )
if ok then
	check( "global constructors", samplecpp.created( "loaded" ) == 1 )
	local counter = samplecpp.newCounter()
	counter:add( "one two two three three three" )
	local word, count = counter:top()
	check( "STL, virtual methods, userdata", word == "three" and count == 3, word .. " x" .. count )
	check( "std::stod", samplecpp.parse( "12.5" ) == 12.5 )
	local value, message = samplecpp.parse( "abc" )
	check( "C++ exception caught in plugin", value == nil and type( message ) == "string", message )
	for i = 1, 2000 do
		local c = samplecpp.newCounter()
		c:add( "a b c" )
	end
	counter = nil
	collectgarbage()
	check( "destructors on garbage collection", samplecpp.created( "counter" ) == 2001 )
end

local ok, message = pcall( require, "plugin.doesnotexist" )
check( "missing plugin is reported", not ok and message:find( "luaopen_plugin_doesnotexist", 1, true ) ~= nil )

local result = failures == 0 and "ALL OK" or ( failures .. " FAILED" )
print( "RESULT: " .. result )

display.setDefault( "background", 0.1, 0.12, 0.16 )
for i = 1, #lines do
	local text = display.newText { text = lines[i], x = 12, y = 14 + 18 * i, font = native.systemFont, fontSize = 12, width = display.contentWidth - 24 }
	text.anchorX, text.anchorY = 0, 0.5
	if lines[i]:sub( 1, 4 ) == "FAIL" then text:setFillColor( 1, 0.4, 0.4 ) end
end
local title = display.newText( result, 12, 14, native.systemFontBold, 16 )
title.anchorX = 0
