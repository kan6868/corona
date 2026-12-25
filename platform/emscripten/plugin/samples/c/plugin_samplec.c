/*
	Sample C plugin for HTML5: local samplec = require "plugin.samplec"

	The same source works on the other platforms, only the way it is compiled differs.
	Build it with: build_plugin plugin.samplec samples/c/plugin_samplec.c
*/

#include "CoronaLua.h"
#include "CoronaMacros.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

CORONA_EXPORT int luaopen_plugin_samplec( lua_State *L );

/* samplec.add( a, b ) */
static int add( lua_State *L )
{
	lua_pushnumber( L, luaL_checknumber( L, 1 ) + luaL_checknumber( L, 2 ) );
	return 1;
}

/* samplec.format( name, number ) */
static int format( lua_State *L )
{
	char buffer[128];
	snprintf( buffer, sizeof( buffer ), "%s = %.3f", luaL_checkstring( L, 1 ), luaL_checknumber( L, 2 ) );
	lua_pushstring( L, buffer );
	return 1;
}

/* samplec.fail( message ) raises a Lua error */
static int fail( lua_State *L )
{
	return luaL_error( L, "samplec: %s", luaL_checkstring( L, 1 ) );
}

/* samplec.call( listener ) calls the listener with an event */
static int call( lua_State *L )
{
	if ( CoronaLuaIsListener( L, 1, "samplec" ) )
	{
		CoronaLuaRef listener = CoronaLuaNewRef( L, 1 );
		CoronaLuaNewEvent( L, "samplec" );
		lua_pushstring( L, "hello from C" );
		lua_setfield( L, -2, "message" );
		CoronaLuaDispatchEvent( L, listener, 0 );
		CoronaLuaDeleteRef( L, listener );
	}
	return 0;
}

/* samplec.work( n ) returns the same number on every platform */
static int work( lua_State *L )
{
	int i, n = luaL_checkint( L, 1 );
	double sum = 0;
	for ( i = 1; i <= n; i++ )
	{
		sum += sqrt( (double) i ) / ( 1 + i % 7 );
	}
	lua_pushnumber( L, sum );
	return 1;
}

CORONA_EXPORT int luaopen_plugin_samplec( lua_State *L )
{
	static const luaL_Reg functions[] =
	{
		{ "add", add },
		{ "format", format },
		{ "fail", fail },
		{ "call", call },
		{ "work", work },
		{ NULL, NULL }
	};

	lua_newtable( L );
	luaL_register( L, NULL, functions );
	return 1;
}
