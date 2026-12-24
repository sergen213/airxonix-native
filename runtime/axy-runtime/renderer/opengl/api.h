#pragma once
// OpenGL 4.5 core entry points and contexts. Functions are loaded at run time; nothing links against libGL or libEGL.
#include <memory>
#include <string>
#define GL_GLEXT_PROTOTYPES                     // only for decltype below
#include <GL/glcorearb.h>

struct SDL_Window;

#define AXY_GL_FUNCTIONS(X) \
    X(glGetError) X(glGetString) X(glGetStringi) X(glGetIntegerv) X(glGetInternalformativ) X(glEnable) X(glDisable) X(glFinish) X(glFlush) X(glPixelStorei) X(glDebugMessageCallback) \
    X(glCreateTextures) X(glGenTextures) X(glDeleteTextures) X(glTextureStorage2D) X(glTextureStorage2DMultisample) X(glTextureSubImage2D) X(glTextureView) X(glGenerateTextureMipmap) X(glGetTextureImage) \
    X(glBindTextureUnit) X(glBindImageTexture) X(glCreateSamplers) X(glDeleteSamplers) X(glSamplerParameteri) X(glSamplerParameterf) X(glSamplerParameterfv) X(glBindSampler) \
    X(glCreateBuffers) X(glDeleteBuffers) X(glNamedBufferStorage) X(glMapNamedBufferRange) X(glCopyNamedBufferSubData) X(glBindBufferRange) \
    X(glCreateVertexArrays) X(glDeleteVertexArrays) X(glBindVertexArray) X(glVertexArrayElementBuffer) \
    X(glCreateFramebuffers) X(glDeleteFramebuffers) X(glNamedFramebufferTexture) X(glNamedFramebufferDrawBuffers) X(glCheckNamedFramebufferStatus) X(glBindFramebuffer) X(glClearNamedFramebufferfv) X(glBlitNamedFramebuffer) \
    X(glCreateShader) X(glShaderSource) X(glCompileShader) X(glGetShaderiv) X(glGetShaderInfoLog) X(glDeleteShader) X(glCreateProgram) X(glAttachShader) X(glLinkProgram) X(glGetProgramiv) X(glGetProgramInfoLog) X(glDeleteProgram) X(glUseProgram) \
    X(glGetUniformLocation) X(glProgramUniform1i) X(glDispatchCompute) X(glMemoryBarrier) X(glDrawArraysInstanced) X(glDrawElementsInstancedBaseVertex) \
    X(glViewport) X(glScissor) X(glClipControl) X(glFrontFace) X(glCullFace) X(glDepthFunc) X(glDepthMask) X(glPolygonOffset) X(glPolygonMode) X(glBlendFuncSeparate) \
    X(glCreateQueries) X(glDeleteQueries) X(glQueryCounter) X(glGetQueryObjectui64v) X(glFenceSync) X(glClientWaitSync) X(glDeleteSync)

namespace axy::render::opengl {
#define X(n) extern decltype(&::n) n;
AXY_GL_FUNCTIONS(X)
#undef X

// A 4.5 core context, for a window or without any surface. Several may exist; activate() switches between them.
class Context {
public:
    static std::unique_ptr<Context> create(SDL_Window*, std::string& error); // null window: offscreen
    virtual ~Context() = default;
    void activate() { if (current_ != this) { if (current_) current_->leave(); enter(); current_ = this; } }

protected:
    void left() { if (current_ == this) { leave(); current_ = nullptr; } }
    virtual void enter() = 0;
    virtual void leave() = 0;

private:
    static inline Context* current_ = nullptr;
};
bool debug_wanted();                            // AXY_GL_DEBUG=1
} // namespace axy::render::opengl
