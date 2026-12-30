#pragma once
#include "hud_internal.hpp"
#include <Windows.h>
#include <GL/gl.h>
#include <type_traits>

namespace hud::native
{
    // Redirect only customized controls to small textures. The game still
    // draws the map, and xChat still owns message selection, fonts and paging.
    // GL_DRAW_FRAMEBUFFER only. Other plugins can use a separate read
    // target and a nonzero draw target for their post-processing.
    constexpr GLenum framebuffer = 0x8CA9, binding = 0x8CA6;
    constexpr GLenum color0 = 0x8CE0, complete = 0x8CD5;
    constexpr GLenum renderbuffer = 0x8D41, renderBinding = 0x8CA7;
    constexpr GLenum stencilAttachment = 0x8D20, stencil8 = 0x8D48;
    struct Functions
    {
        void (APIENTRY *gen)(GLsizei,GLuint*);
        void (APIENTRY *bind)(GLenum,GLuint);
        void (APIENTRY *attach)(GLenum,GLenum,GLenum,GLuint,GLint);
        GLenum (APIENTRY *check)(GLenum);
        void (APIENTRY *destroy)(GLsizei,const GLuint*);
        void (APIENTRY *genBuffer)(GLsizei,GLuint*);
        void (APIENTRY *bindBuffer)(GLenum,GLuint);
        void (APIENTRY *storage)(GLenum,GLenum,GLsizei,GLsizei);
        void (APIENTRY *attachBuffer)(GLenum,GLenum,GLenum,GLuint);
        void (APIENTRY *destroyBuffer)(GLsizei,const GLuint*);
        bool stencilReady = false;
        bool ready = false;
        bool tried = false;

        bool Load()
        {
            if (!tried)
            {
                tried = true;
                auto load = [](auto& proc, const char* name) {
                    const auto p = wglGetProcAddress(name);
                    if (uintptr_t(p) <= 3 || uintptr_t(p) == UINTPTR_MAX)
                        return false;
                    proc = reinterpret_cast<std::remove_reference_t<decltype(proc)>>(p);
                    return true;
                };
                ready = load(gen,"glGenFramebuffers") && load(bind,"glBindFramebuffer") &&
                    load(attach,"glFramebufferTexture2D") && load(check,"glCheckFramebufferStatus")
                    && load(destroy,"glDeleteFramebuffers");
                stencilReady = ready && load(genBuffer,"glGenRenderbuffers") &&
                    load(bindBuffer,"glBindRenderbuffer") && load(storage,"glRenderbufferStorage") &&
                    load(attachBuffer,"glFramebufferRenderbuffer") && load(destroyBuffer,"glDeleteRenderbuffers");
            }
            return ready;
        }
    };
    inline Functions gl;

    struct Layer
    {
        GLuint target = 0, image = 0, stencil = 0;
        GLint previous = 0;
        int width = 0, height = 0;
        Rect source{};
        bool seen = false, captured = false, failed = false;

        void Release()
        {
            if (target) gl.destroy(1,&target);
            if (stencil) gl.destroyBuffer(1,&stencil);
            if (image) glDeleteTextures(1,&image);
            *this = {};
        }

        bool Begin(int x, int y, int w, int h, bool map = false, float scale = 1)
        {
            if (!gl.Load() || (map && !gl.stencilReady)) return false;
            GLint view[4];
            glGetIntegerv(GL_VIEWPORT,view);
            glGetIntegerv(binding,&previous);
            if (view[0] || view[1] || view[2] <= 0 || view[3] <= 0)
                return false;
            // Render enlarged controls at integer density. Preserve the
            // native projection, marker coordinates and mission extent.
            int density = scale > 2 ? 3 : scale > 1 ? 2 : 1;
            if (density > 1)
            {
                GLint limit[2], maxTexture;
                glGetIntegerv(GL_MAX_VIEWPORT_DIMS,limit);
                glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxTexture);
                while (density > 1 && (view[2]*density > limit[0] || view[3]*density > limit[1]
                    || w*density > maxTexture || h*density > maxTexture))
                    --density;
            }
            const int bottom = y+h-view[3];
            w *= density;
            h *= density;
            if (!target) gl.gen(1,&target);
            if (!image) glGenTextures(1,&image);
            if (!target || !image) return false;
            gl.bind(framebuffer,target);
            if (width != w || height != h || (map && !stencil))
            {
                width = height = 0;
                GLint old;
                glGetIntegerv(GL_TEXTURE_BINDING_2D,&old);
                glBindTexture(GL_TEXTURE_2D,image);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812F); // clamp to edge
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812F);
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
                glBindTexture(GL_TEXTURE_2D,old);
                gl.attach(framebuffer,color0,GL_TEXTURE_2D,image,0);
                // Tribes writes the circular or square mask before rendering
                // terrain. A color-only FBO silently ignores its stencil test.
                if (map)
                {
                    if (!stencil) gl.genBuffer(1,&stencil);
                    if (!stencil)
                    {
                        gl.bind(framebuffer,previous);
                        return false;
                    }
                    glGetIntegerv(renderBinding,&old);
                    gl.bindBuffer(renderbuffer,stencil);
                    gl.storage(renderbuffer,stencil8,w,h);
                    gl.bindBuffer(renderbuffer,old);
                    gl.attachBuffer(framebuffer,stencilAttachment,renderbuffer,stencil);
                }
                if (gl.check(framebuffer) != complete)
                {
                    gl.bind(framebuffer,previous);
                    return false;
                }
                width = w;
                height = h;
            }
            // Game coordinates start at the upper left. The texture itself
            // clips at the native control bounds, even when chat sets a clip.
            glPushAttrib(GL_VIEWPORT_BIT | GL_SCISSOR_BIT);
            glDisable(GL_SCISSOR_TEST);
            glViewport(-x*density,bottom*density,view[2]*density,view[3]*density);
            GLfloat clear[4];
            glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);
            glClearColor(0,0,0,0);
            if (map)
            {
                glPushAttrib(GL_STENCIL_BUFFER_BIT);
                glStencilMask(~0u);
                glClearStencil(0);
                glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
                glPopAttrib();
            }
            else
                glClear(GL_COLOR_BUFFER_BIT);
            glClearColor(clear[0],clear[1],clear[2],clear[3]);
            return true;
        }

        void End()
        {
            gl.bind(framebuffer,previous);
            glPopAttrib();
            captured = true;
        }
    };
}
