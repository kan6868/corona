//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Core/Rtt_Build.h"

struct lua_State;

namespace Rtt
{
	class EmscriptenCPluginLoader
	{
		public:
			/// Compiles C/C++ plugins packaged with the app as WebAssembly side modules.
			/// Returns true if there are any. In this case "onReady" is called later, when all of them are loaded.
			/// Returns false if there is nothing to wait for, and "onReady" will not be called.
			static bool Preload(void (*onReady)());
			static int Loader(lua_State *L);
		private:
			static int LualoadCInvoker(lua_State *L);
	};
}
