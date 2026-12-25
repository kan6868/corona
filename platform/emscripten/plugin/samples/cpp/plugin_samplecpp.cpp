//
//	Sample C++ plugin for HTML5: local samplecpp = require "plugin.samplecpp"
//
//	Build it with: build_plugin plugin.samplecpp samples/cpp/plugin_samplecpp.cpp --exceptions
//	"--exceptions" is only needed because of try/catch in parse().
//

#include "CoronaLua.h"
#include "CoronaMacros.h"

#include <algorithm>
#include <map>
#include <memory>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

CORONA_EXPORT int luaopen_plugin_samplecpp( lua_State *L );

namespace
{
	const char kMetatableName[] = "plugin.samplecpp.counter";

	// Global object: its constructor runs when the plugin is loaded, before main.lua
	struct Registry
	{
		std::map< std::string, int > created;
		Registry() { created["loaded"] = 1; }
	} gRegistry;

	struct Counter
	{
		virtual ~Counter() {}
		virtual void Add( const std::string& word ) { fWords[word]++; }
		std::map< std::string, int > fWords;
	};

	Counter* ToCounter( lua_State *L )
	{
		return *(Counter **) luaL_checkudata( L, 1, kMetatableName );
	}

	// samplecpp.newCounter()
	int NewCounter( lua_State *L )
	{
		Counter **ud = (Counter **) lua_newuserdata( L, sizeof( Counter * ) );
		*ud = new Counter;
		luaL_getmetatable( L, kMetatableName );
		lua_setmetatable( L, -2 );
		gRegistry.created["counter"]++;
		return 1;
	}

	// counter:add( text )
	int Add( lua_State *L )
	{
		Counter *counter = ToCounter( L );
		std::istringstream stream( luaL_checkstring( L, 2 ) );
		std::string word;
		while ( stream >> word )
		{
			counter->Add( word );
		}
		return 0;
	}

	// counter:top() returns the most used word and its count
	int Top( lua_State *L )
	{
		Counter *counter = ToCounter( L );
		std::vector< std::pair< std::string, int > > words( counter->fWords.begin(), counter->fWords.end() );
		if ( words.empty() )
		{
			return 0;
		}
		std::stable_sort( words.begin(), words.end(),
			[]( const std::pair< std::string, int >& a, const std::pair< std::string, int >& b ) { return a.second > b.second; } );
		lua_pushstring( L, words[0].first.c_str() );
		lua_pushinteger( L, words[0].second );
		return 2;
	}

	int Gc( lua_State *L )
	{
		delete ToCounter( L );
		return 0;
	}

	int Created( lua_State *L )
	{
		lua_pushinteger( L, gRegistry.created[luaL_checkstring( L, 1 )] );
		return 1;
	}

	// samplecpp.parse( text ) returns number, or nil and an error message
	int Parse( lua_State *L )
	{
		std::string text = luaL_checkstring( L, 1 );
		try
		{
			lua_pushnumber( L, std::stod( text ) );
			return 1;
		}
		catch ( const std::exception& e )
		{
			lua_pushnil( L );
			lua_pushfstring( L, "can't parse '%s' (%s)", text.c_str(), e.what() );
			return 2;
		}
	}
}

CORONA_EXPORT int luaopen_plugin_samplecpp( lua_State *L )
{
	static const luaL_Reg kMethods[] =
	{
		{ "add", Add },
		{ "top", Top },
		{ "__gc", Gc },
		{ NULL, NULL }
	};
	static const luaL_Reg kFunctions[] =
	{
		{ "newCounter", NewCounter },
		{ "created", Created },
		{ "parse", Parse },
		{ NULL, NULL }
	};

	luaL_newmetatable( L, kMetatableName );
	lua_pushvalue( L, -1 );
	lua_setfield( L, -2, "__index" );
	luaL_register( L, NULL, kMethods );
	lua_pop( L, 1 );

	lua_newtable( L );
	luaL_register( L, NULL, kFunctions );
	return 1;
}
