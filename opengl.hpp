#pragma once

#define VERTEX_POINTER_SIZE 4
#define VERTEX_POINTER_STRIDE 16
#define TEXCOORD_POINTER_SIZE 2
#define TEXCOORD_POINTER_STRIDE 0

// Missing from opengl/gl.h
#define GL_ARRAY_ELEMENT_LOCK_FIRST_EXT 0x81A8
#define GL_ARRAY_ELEMENT_LOCK_COUNT_EXT 0x81A9
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#define GL_MAX_TEXTURE_UNITS 0x84E2
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_ARRAY_BUFFER 0x8892
#define GL_ARRAY_BUFFER_BINDING 0x8894
#define GL_STATIC_DRAW 0x88E4
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_LINK_STATUS 0x8B82
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_COMPRESSED_RG_RGTC2 0x8DBD

#include <atomic>
#include "opengl/gl.h"
#include "imgui/imgui.h"
#include "imgui/backends/imgui_impl_opengl2.h"
#include "imgui/backends/imgui_impl_win32.h"
//#include "fingerprint.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace model { class CustomModel; }

namespace opengl
{
	void ReleaseBuffers(model::CustomModel& model);
	extern std::atomic<bool> showImGuiMenu;

	bool CanBend(void); // whether the graphics card can draw models with bones

	typedef BOOL(__stdcall* wglSwapBuffers)(int*);
	extern wglSwapBuffers originalWglSwapBuffers;
	BOOL __stdcall wglSwapBuffersHook(int* arg1);

	typedef BOOL(__stdcall* wglMakeCurrent)(HDC hdc, HGLRC hglrc);
	extern wglMakeCurrent originalWglMakeCurrent;
	BOOL __stdcall wglMakeCurrentHook(HDC hdc, HGLRC hglrc);

	typedef void(__stdcall* glDrawArrays)(int, int, int);
	extern glDrawArrays originalGlDrawArrays;
	void __stdcall glDrawArraysHook(int mode, int first, int count);

	typedef void(__stdcall* glDrawElements)(unsigned int, int, unsigned int, const void*);
	extern glDrawElements originalGlDrawElements;
	void __stdcall glDrawElementsHook(unsigned int mode, int count, unsigned int type, const void* indices);

	typedef void(__stdcall* glEnableClientState)(unsigned int);
	extern glEnableClientState originalGlEnableClientState;
	void __stdcall glEnableClientStateHook(unsigned int array);

	typedef void(__stdcall* glDisableClientState)(unsigned int);
	extern glDisableClientState originalGlDisableClientState;
	void __stdcall glDisableClientStateHook(unsigned int array);
	
	extern bool vertexArrayEnabled;
	extern bool textureCoordArrayEnabled;
	extern bool normalArrayEnabled;

	typedef void(__stdcall* glVertexPointer)(unsigned int, unsigned int, unsigned int, void*);

	extern glVertexPointer originalGlVertexPointer;
	void __stdcall glVertexPointerHook(unsigned int size, unsigned int type, unsigned int stride, void* data);
	typedef void(__stdcall* glTexCoordPointer)(unsigned int, unsigned int, unsigned int, void*);

	extern glTexCoordPointer originalGlTexCoordPointer;
	void __stdcall glTexCoordPointerHook(unsigned int size, unsigned int type, unsigned int stride, void* data);

	typedef void(__stdcall* glNormalPointer)(int, int, void*);
	extern glNormalPointer originalGlNormalPointer;
	void __stdcall glNormalPointerHook(unsigned int type, unsigned int stride, void* data);

	typedef void(__stdcall* glRotatef)(GLfloat angle, GLfloat x, GLfloat y, GLfloat z);
	extern glRotatef originalGlRotatef;

	typedef void(__stdcall* glTranslatef)(GLfloat x, GLfloat y, GLfloat z);
	extern glTranslatef originalGlTranslatef;

	typedef void(__stdcall* glScalef)(GLfloat x, GLfloat y, GLfloat z);
	extern glScalef originalGlScalef;

	typedef void(__stdcall* glGenTextures)(unsigned int, unsigned int*);
	extern glGenTextures originalGlGenTextures;

	typedef void(__stdcall* glBindTexture)(int, int);
	extern glBindTexture originalGlBindTexture;
	void __stdcall glBindTextureHook(int target, int texture);

	typedef void(__stdcall* glTexParameteri)(int, int, int);
	extern glTexParameteri originalGlTexParameteri;

	typedef void(__stdcall* glTexEnvi)(int, int, int);
	extern glTexEnvi originalGlTexEnvi;

	typedef void(__stdcall* glEnable)(int);
	extern glEnable originalGlEnable;

	typedef void(__stdcall* glDeleteTextures)(GLsizei, const GLuint*);
	extern glDeleteTextures originalGlDeleteTextures;

	typedef void(__stdcall* glGetIntegerv)(GLenum, GLint*);
	extern glGetIntegerv originalGlGetIntegerv;

	typedef const GLubyte*(__stdcall* glGetString)(GLenum);
	extern glGetString originalGlGetString;

	typedef GLboolean(__stdcall* glIsEnabled)(GLenum);
	extern glIsEnabled originalGlIsEnabled;

	typedef void(__stdcall* glPushClientAttrib)(GLbitfield);
	extern glPushClientAttrib originalGlPushClientAttrib;

	typedef void(__stdcall* glPopClientAttrib)(void);
	extern glPopClientAttrib originalGlPopClientAttrib;

	typedef void(__stdcall* glPushAttrib)(GLbitfield);
	extern glPushAttrib originalGlPushAttrib;

	typedef void(__stdcall* glPopAttrib)(void);
	extern glPopAttrib originalGlPopAttrib;

	typedef void(__stdcall* glMatrixMode)(GLenum);
	extern glMatrixMode originalGlMatrixMode;

	typedef void(__stdcall* glPushMatrix)(void);
	extern glPushMatrix originalGlPushMatrix;

	typedef void(__stdcall* glPopMatrix)(void);
	extern glPopMatrix originalGlPopMatrix;

	typedef void(__stdcall* glMultMatrixf)(const GLfloat*);
	extern glMultMatrixf originalGlMultMatrixf;

	typedef void(__stdcall* glDisable)(GLenum);
	extern glDisable originalGlDisable;
}
