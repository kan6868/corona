//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

// Loads C/C++ plugins packaged with the app as WebAssembly side modules ("plugin_name.wasm").
//
// Browsers only compile small modules synchronously on the main thread, while Lua's require() is synchronous.
// So all the side modules are compiled and linked before main.lua starts, and require() only has to look up
// "luaopen_plugin_name" afterwards.
//
// This needs an engine linked with MAIN_MODULE (see gmake/build_app.sh). In the regular engine
// these functions do nothing.

var cPluginLibrary =
{
	$CoronaCPlugins: {
		opens: {},		// "luaopen_plugin_name" -> function pointer
		errors: {},		// "plugin_name" -> why the module could not be loaded
	},

#if MAIN_MODULE
	// A side module starts with a custom section called "dylink" or "dylink.0", depending on the Emscripten version
	$CoronaCPluginIsSideModule: function (bytes) {
		var header = [0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x00];
		for (var i = 0; i < header.length; i++) {
			if (bytes[i] !== header[i]) return false;
		}
		var offset = header.length;
		while (bytes[offset++] & 0x80);		// skip section size
		var name = '';
		for (var i = 1; i <= 6; i++) {
			name += String.fromCharCode(bytes[offset + i]);
		}
		return name === 'dylink';
	},

	$CoronaCPluginFindFiles__deps: ['$FS', '$CoronaCPluginIsSideModule'],
	$CoronaCPluginFindFiles: function () {
		var result = [];
		var skip = ['/dev', '/proc', '/home', '/tmp'];
		(function walk(node, path) {
			Object.keys(node.contents).sort().forEach(function (name) {
				var child = node.contents[name];
				var childPath = path + '/' + name;
				if (FS.isDir(child.mode)) {
					// other file systems (IDBFS) are mounted on top of a directory and are never part of the app
					if (!child.mounted && skip.indexOf(childPath) < 0) walk(child, childPath);
				}
				else if (/\.wasm$/.test(name) && CoronaCPluginIsSideModule(FS.readFile(childPath))) {
					result.push(childPath);
				}
			});
		})(FS.root, '');
		return result;
	},

	// Replaces the function Emscripten uses to allocate global variables of side modules. The original in 2.0.34 doesn't
	// clear the memory if the runtime is already initialized, so "static int x;" started with garbage.
	$getMemory__deps: ['$zeroMemory', 'malloc'],
	$getMemory: function (size) {
		var address = _malloc(size);
		if (!address) throw new Error('not enough memory');
		zeroMemory(address, size);
		return address;
	},

	// Names of everything the module needs but neither the engine nor the module itself has.
	// Without this check a missing function would only show up as a crash when it is called.
	$CoronaCPluginMissingSymbols: function (module) {
		var own = {};
		WebAssembly.Module.exports(module).forEach(function (e) { own[e.name] = true; });
		function engineHas(name) {
			if (/^__cxa_find_matching_catch_/.test(name)) {
				// One JavaScript function, the number is the count of its arguments
				asmLibraryArg[name] = asmLibraryArg[name] || Module['___cxa_find_matching_catch'];
			}
			if (/^_Z/.test(name)) return false;		// internal C++ functions, different in every build
			return asmLibraryArg[name] || Module['_' + name] || /^invoke_/.test(name);
		}
		var missing = {};
		WebAssembly.Module.imports(module).forEach(function (i) {
			var isAddress = i.module.indexOf('GOT.') === 0;
			if (i.kind !== 'function' && !isAddress) return;		// memory, table and base addresses
			if (!own[i.name] && !engineHas(i.name)) missing[i.name] = true;
		});
		return Object.keys(missing);
	},

	jsCPluginPreload__deps: ['$CoronaCPlugins', '$CoronaCPluginFindFiles', '$CoronaCPluginMissingSymbols', '$CoronaCPluginJSFunctions', '$FS', '$LDSO', '$loadDynamicLibrary', '$callUserCallback'],
	jsCPluginPreload: function (onReady) {
		var files = CoronaCPluginFindFiles();
		if (files.length === 0) {
			return 0;
		}

		CoronaCPluginJSFunctions();

		// Let plugins import functions of the engine directly. Otherwise every call goes through JavaScript wrappers,
		// and taking an address of such function fails.
		Object.keys(Module['asm']).forEach(function (name) {
			var value = Module['asm'][name];
			if (typeof value === 'function' && !asmLibraryArg[name] && !/^(orig\$)?_Z/.test(name)) asmLibraryArg[name] = value;
		});

		function load(path) {
			return WebAssembly.compile(FS.readFile(path)).then(function (module) {
				var missing = CoronaCPluginMissingSymbols(module);
				if (missing.length > 0) {
					throw new Error('the engine does not provide: ' + missing.join(', '));
				}
				// Symbols stay local to the plugin, so that plugins can not clash with each other
				return loadDynamicLibrary(path, { loadAsync: true, global: false, nodelete: true, fs: FS });
			}).then(function () {
				var exports = LDSO.loadedLibsByName[path].module;
				Object.keys(exports).forEach(function (name) {
					if (/^luaopen_/.test(name) && !CoronaCPlugins.opens[name]) {
						CoronaCPlugins.opens[name] = addFunction(exports[name], 'ii');
					}
					// Helpers to call functions with 64 bit arguments from JavaScript, needed for C++ exceptions
					if (/^dynCall_/.test(name) && !Module[name]) {
						Module[name] = exports[name];
					}
				});
			}).catch(function (e) {
				var name = path.substring(1).replace(/\.wasm$/, '').replace(/\//g, '_');
				CoronaCPlugins.errors[name] = path + ': ' + (e.message || e);
				err('WARNING: failed to load plugin ' + CoronaCPlugins.errors[name]);
			});
		}

		// One after another, to have the same result no matter how long each of them takes to compile
		files.reduce(function (chain, path) {
			return chain.then(function () { return load(path); });
		}, Promise.resolve()).then(function () {
			callUserCallback(function () { {{{ makeDynCall('v', 'onReady') }}}(); });
		});
		return 1;
	},
#else
	jsCPluginPreload: function (onReady) {
		return 0;
	},
#endif

	// Returns function pointer or 0
	jsCPluginFind__deps: ['$CoronaCPlugins'],
	jsCPluginFind: function (symbol) {
		return CoronaCPlugins.opens[UTF8ToString(symbol)] || 0;
	},

	// Returns malloc'ed string or 0
	jsCPluginGetError__deps: ['$CoronaCPlugins', 'malloc'],
	jsCPluginGetError: function (name) {
		var error = CoronaCPlugins.errors[UTF8ToString(name)];
		if (!error) return 0;
		var size = lengthBytesUTF8(error) + 1;
		var str = _malloc(size);
		stringToUTF8(error, str, size);
		return str;
	},
};

#if MAIN_MODULE
// JavaScript library functions the engine itself doesn't call have to be published for plugins explicitly
(function () {
	var names = Object.keys(LibraryManager.library).filter(function (name) {
		if (/__(deps|sig|asm|proxy|postset|import|internal|docs|noleakcheck|unimplemented)$/.test(name)) return false;		// attributes of functions
		return /^gl[A-Z]/.test(name)
			|| /^(__cxa_|__resumeException$|llvm_eh_typeid_for$)/.test(name)
			|| /^emscripten_(run_script(_int|_string)?|get_now|random)$/.test(name);
	});
	cPluginLibrary.$CoronaCPluginJSFunctions__deps = names;
	cPluginLibrary.$CoronaCPluginJSFunctions = '=function () {\n' + names.map(function (name) {
		return "if (!Module['_" + name + "']) Module['_" + name + "'] = _" + name + ";\n";
	}).join('') + '}';
})();
#endif

mergeInto(LibraryManager.library, cPluginLibrary);
