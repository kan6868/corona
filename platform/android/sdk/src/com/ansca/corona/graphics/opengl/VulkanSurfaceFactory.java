//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

package com.ansca.corona.graphics.opengl;

import javax.microedition.khronos.egl.EGL10;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.egl.EGLDisplay;
import javax.microedition.khronos.egl.EGLSurface;


/**
 * Lets the native side render to the window with Vulkan, while the thread, the life cycle, and everything else about
 * the GLSurfaceView stay the way they are with OpenGL.
 * <p>
 * A window can only belong to one of OpenGL and Vulkan. So Vulkan gets it, and OpenGL gets a tiny surface that is
 * never seen. If Vulkan does not work out, then OpenGL gets the window after all.
 * <p>
 * All of this gets called on the OpenGL thread, apart from isUsingVulkan().
 */
class VulkanSurfaceFactory implements GLSurfaceView.EGLWindowSurfaceFactory, GLSurfaceView.EGLConfigChooser {
	private static final int EGL_OPENGL_ES2_BIT = 4;

	/** Before Android 10 drivers were not held to much of a standard. Only use those if an app insists. */
	private static final int MIN_SDK_VERSION = 29;

	private enum State { UNDECIDED, VULKAN, OPENGL }

	private final com.ansca.corona.CoronaRuntime fRuntime;
	private final boolean fIsRequired;
	private final int fDepthSize;
	private final int fStencilSize;
	private volatile State fState;

	/** Determines if the given "backend" setting asks for Vulkan. */
	static boolean isWanted(String backend) {
		return "wantVulkan".equals(backend) || isRequired(backend);
	}

	/** Determines if the given "backend" setting rules out OpenGL. */
	static boolean isRequired(String backend) {
		return "requireVulkan".equals(backend);
	}

	VulkanSurfaceFactory(com.ansca.corona.CoronaRuntime runtime, boolean isRequired, int depthSize, int stencilSize) {
		fRuntime = runtime;
		fIsRequired = isRequired;
		fDepthSize = depthSize;
		fStencilSize = stencilSize;
		fState = (isRequired || (android.os.Build.VERSION.SDK_INT >= MIN_SDK_VERSION)) ? State.UNDECIDED : State.OPENGL;
	}

	boolean isUsingVulkan() {
		return fState == State.VULKAN;
	}

	/** Finds a configuration that does for a window as well as for the tiny surface, since we cannot tell yet. */
	@Override
	public EGLConfig chooseConfig(EGL10 egl, EGLDisplay display) {
		EGLConfig config = findConfig(egl, display, EGL10.EGL_WINDOW_BIT | EGL10.EGL_PBUFFER_BIT);
		if (config == null) {
			if (fState == State.UNDECIDED) {
				fState = State.OPENGL;
			}
			config = findConfig(egl, display, EGL10.EGL_WINDOW_BIT);
		}
		if (config == null) {
			throw new IllegalArgumentException("No config chosen");
		}
		return config;
	}

	private EGLConfig findConfig(EGL10 egl, EGLDisplay display, int surfaceType) {
		int[] spec = {
			EGL10.EGL_RED_SIZE, 8,
			EGL10.EGL_GREEN_SIZE, 8,
			EGL10.EGL_BLUE_SIZE, 8,
			EGL10.EGL_ALPHA_SIZE, 8,
			EGL10.EGL_DEPTH_SIZE, fDepthSize,
			EGL10.EGL_STENCIL_SIZE, fStencilSize,
			EGL10.EGL_SURFACE_TYPE, surfaceType,
			EGL10.EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
			EGL10.EGL_NONE
		};
		int[] count = new int[1];
		if (!egl.eglChooseConfig(display, spec, null, 0, count) || (count[0] <= 0)) {
			return null;
		}
		EGLConfig[] configs = new EGLConfig[count[0]];
		if (!egl.eglChooseConfig(display, spec, configs, configs.length, count)) {
			return null;
		}

		// The ones with more bits come first, but we want exactly these. (10 bits per color would not match the window.)
		for (int index = 0; index < count[0]; index++) {
			if ((getAttribute(egl, display, configs[index], EGL10.EGL_RED_SIZE) == 8) &&
			    (getAttribute(egl, display, configs[index], EGL10.EGL_GREEN_SIZE) == 8) &&
			    (getAttribute(egl, display, configs[index], EGL10.EGL_BLUE_SIZE) == 8) &&
			    (getAttribute(egl, display, configs[index], EGL10.EGL_ALPHA_SIZE) == 8)) {
				return configs[index];
			}
		}
		return null;
	}

	private int getAttribute(EGL10 egl, EGLDisplay display, EGLConfig config, int attribute) {
		int[] value = new int[1];
		return egl.eglGetConfigAttrib(display, config, attribute, value) ? value[0] : 0;
	}

	@Override
	public EGLSurface createWindowSurface(EGL10 egl, EGLDisplay display, EGLConfig config, Object nativeWindow) {
		if (fState != State.OPENGL) {
			android.view.Surface surface = ((android.view.SurfaceHolder)nativeWindow).getSurface();
			if (com.ansca.corona.JavaToNativeShim.vulkanSurfaceCreated(fRuntime, surface)) {
				fState = State.VULKAN;
				int[] attributes = { EGL10.EGL_WIDTH, 1, EGL10.EGL_HEIGHT, 1, EGL10.EGL_NONE };
				return egl.eglCreatePbufferSurface(display, config, attributes);
			}

			// Once the app is running there is no way back. The window was probably gone already, so wait for the next one.
			if (fState == State.VULKAN) {
				return null;
			}
			if (fIsRequired) {
				throw new RuntimeException("Unable to start Vulkan, which this app requires");
			}
			android.util.Log.i("Corona", "Unable to start Vulkan, using OpenGL instead");
			fState = State.OPENGL;
		}

		try {
			return egl.eglCreateWindowSurface(display, config, nativeWindow, null);
		}
		catch (IllegalArgumentException ex) {
			// Same as in GLSurfaceView: the window can be gone before we get to know.
			android.util.Log.e("Corona", "eglCreateWindowSurface", ex);
			return null;
		}
	}

	@Override
	public void destroySurface(EGL10 egl, EGLDisplay display, EGLSurface surface) {
		if (fState == State.VULKAN) {
			com.ansca.corona.JavaToNativeShim.vulkanSurfaceDestroyed(fRuntime);
		}
		egl.eglDestroySurface(display, surface);
	}
}
