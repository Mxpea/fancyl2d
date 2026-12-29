#include <glad/glad.h>
#include <stddef.h>
#include <stdlib.h>

struct gladGLversionStruct GLVersion = {0, 0};

PFNGLENABLEPROC glad_glEnable = NULL;
PFNGLDISABLEPROC glad_glDisable = NULL;
PFNGLISENABLEDPROC glad_glIsEnabled = NULL;
PFNGLGETINTEGERVPROC glad_glGetIntegerv = NULL;
PFNGLGETBOOLEANVPROC glad_glGetBooleanv = NULL;
PFNGLGETFLOATVPROC glad_glGetFloatv = NULL;
PFNGLGETERRORPROC glad_glGetError = NULL;
PFNGLGETSTRINGPROC glad_glGetString = NULL;
PFNGLVIEWPORTPROC glad_glViewport = NULL;
PFNGLSCISSORPROC glad_glScissor = NULL;
PFNGLBLENDFUNCSEPARATEPROC glad_glBlendFuncSeparate = NULL;
PFNGLBLENDEQUATIONSEPARATEPROC glad_glBlendEquationSeparate = NULL;
PFNGLCOLORMASKPROC glad_glColorMask = NULL;
PFNGLCLEARCOLORPROC glad_glClearColor = NULL;
PFNGLCLEARPROC glad_glClear = NULL;
PFNGLFRONTFACEPROC glad_glFrontFace = NULL;
PFNGLCULLFACEPROC glad_glCullFace = NULL;
PFNGLPIXELSTOREIPROC glad_glPixelStorei = NULL;
PFNGLDRAWELEMENTSPROC glad_glDrawElements = NULL;
PFNGLDRAWELEMENTSBASEVERTEXPROC glad_glDrawElementsBaseVertex = NULL;
PFNGLREADPIXELSPROC glad_glReadPixels = NULL;
PFNGLFINISHPROC glad_glFinish = NULL;

PFNGLGENTEXTURESPROC glad_glGenTextures = NULL;
PFNGLDELETETEXTURESPROC glad_glDeleteTextures = NULL;
PFNGLBINDTEXTUREPROC glad_glBindTexture = NULL;
PFNGLACTIVETEXTUREPROC glad_glActiveTexture = NULL;
PFNGLTEXIMAGE2DPROC glad_glTexImage2D = NULL;
PFNGLTEXPARAMETERIPROC glad_glTexParameteri = NULL;
PFNGLGETTEXLEVELPARAMETERIVPROC glad_glGetTexLevelParameteriv = NULL;
PFNGLGENERATEMIPMAPPROC glad_glGenerateMipmap = NULL;
PFNGLBINDSAMPLERPROC glad_glBindSampler = NULL;

PFNGLGENVERTEXARRAYSPROC glad_glGenVertexArrays = NULL;
PFNGLDELETEVERTEXARRAYSPROC glad_glDeleteVertexArrays = NULL;
PFNGLBINDVERTEXARRAYPROC glad_glBindVertexArray = NULL;
PFNGLGENBUFFERSPROC glad_glGenBuffers = NULL;
PFNGLDELETEBUFFERSPROC glad_glDeleteBuffers = NULL;
PFNGLBINDBUFFERPROC glad_glBindBuffer = NULL;
PFNGLBUFFERDATAPROC glad_glBufferData = NULL;
PFNGLBUFFERSUBDATAPROC glad_glBufferSubData = NULL;
PFNGLENABLEVERTEXATTRIBARRAYPROC glad_glEnableVertexAttribArray = NULL;
PFNGLDISABLEVERTEXATTRIBARRAYPROC glad_glDisableVertexAttribArray = NULL;
PFNGLVERTEXATTRIBPOINTERPROC glad_glVertexAttribPointer = NULL;

PFNGLGENFRAMEBUFFERSPROC glad_glGenFramebuffers = NULL;
PFNGLDELETEFRAMEBUFFERSPROC glad_glDeleteFramebuffers = NULL;
PFNGLBINDFRAMEBUFFERPROC glad_glBindFramebuffer = NULL;
PFNGLFRAMEBUFFERTEXTURE2DPROC glad_glFramebufferTexture2D = NULL;
PFNGLCHECKFRAMEBUFFERSTATUSPROC glad_glCheckFramebufferStatus = NULL;
PFNGLBLITFRAMEBUFFERPROC glad_glBlitFramebuffer = NULL;

PFNGLCREATESHADERPROC glad_glCreateShader = NULL;
PFNGLSHADERSOURCEPROC glad_glShaderSource = NULL;
PFNGLCOMPILESHADERPROC glad_glCompileShader = NULL;
PFNGLGETSHADERIVPROC glad_glGetShaderiv = NULL;
PFNGLGETSHADERINFOLOGPROC glad_glGetShaderInfoLog = NULL;
PFNGLDELETESHADERPROC glad_glDeleteShader = NULL;
PFNGLCREATEPROGRAMPROC glad_glCreateProgram = NULL;
PFNGLATTACHSHADERPROC glad_glAttachShader = NULL;
PFNGLDETACHSHADERPROC glad_glDetachShader = NULL;
PFNGLLINKPROGRAMPROC glad_glLinkProgram = NULL;
PFNGLGETPROGRAMIVPROC glad_glGetProgramiv = NULL;
PFNGLGETPROGRAMINFOLOGPROC glad_glGetProgramInfoLog = NULL;
PFNGLUSEPROGRAMPROC glad_glUseProgram = NULL;
PFNGLDELETEPROGRAMPROC glad_glDeleteProgram = NULL;
PFNGLGETUNIFORMLOCATIONPROC glad_glGetUniformLocation = NULL;
PFNGLUNIFORM1IPROC glad_glUniform1i = NULL;
PFNGLUNIFORM1FPROC glad_glUniform1f = NULL;
PFNGLUNIFORM4FPROC glad_glUniform4f = NULL;
PFNGLUNIFORMMATRIX4FVPROC glad_glUniformMatrix4fv = NULL;

static int parse_gl_version(const char* version_str, int* major, int* minor) {
    if (version_str == NULL) {
        return 0;
    }
    const char* p = version_str;
    while (*p != '\0' && (*p < '0' || *p > '9')) {
        ++p;
    }
    if (*p == '\0') {
        return 0;
    }
    char* end = NULL;
    long maj = strtol(p, &end, 10);
    if (end == p || *end != '.') {
        return 0;
    }
    p = end + 1;
    long min = strtol(p, &end, 10);
    if (end == p) {
        return 0;
    }
    *major = (int)maj;
    *minor = (int)min;
    return 1;
}

#define FL2D_LOAD_GL(type, name) \
    do { \
        glad_##name = (type)load(#name); \
        if (glad_##name == NULL) { \
            return 0; \
        } \
    } while (0)

int gladLoadGLLoader(GLADloadproc load) {
    GLVersion.major = 0;
    GLVersion.minor = 0;

    if (load == NULL) {
        return 0;
    }

    FL2D_LOAD_GL(PFNGLGETINTEGERVPROC, glGetIntegerv);
    FL2D_LOAD_GL(PFNGLGETERRORPROC, glGetError);
    FL2D_LOAD_GL(PFNGLGETSTRINGPROC, glGetString);

    int major = 0;
    int minor = 0;
    glad_glGetIntegerv(GL_MAJOR_VERSION, &major);
    glad_glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (glad_glGetError() != GL_NO_ERROR || major <= 0) {
        const char* ver = (const char*)glad_glGetString(GL_VERSION);
        if (!parse_gl_version(ver, &major, &minor)) {
            return 0;
        }
    }
    GLVersion.major = major;
    GLVersion.minor = minor;
    if (major < 3 || (major == 3 && minor < 3)) {
        return 0;
    }

    FL2D_LOAD_GL(PFNGLENABLEPROC, glEnable);
    FL2D_LOAD_GL(PFNGLDISABLEPROC, glDisable);
    FL2D_LOAD_GL(PFNGLISENABLEDPROC, glIsEnabled);
    FL2D_LOAD_GL(PFNGLGETBOOLEANVPROC, glGetBooleanv);
    FL2D_LOAD_GL(PFNGLGETFLOATVPROC, glGetFloatv);
    FL2D_LOAD_GL(PFNGLVIEWPORTPROC, glViewport);
    FL2D_LOAD_GL(PFNGLSCISSORPROC, glScissor);
    FL2D_LOAD_GL(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate);
    FL2D_LOAD_GL(PFNGLBLENDEQUATIONSEPARATEPROC, glBlendEquationSeparate);
    FL2D_LOAD_GL(PFNGLCOLORMASKPROC, glColorMask);
    FL2D_LOAD_GL(PFNGLCLEARCOLORPROC, glClearColor);
    FL2D_LOAD_GL(PFNGLCLEARPROC, glClear);
    FL2D_LOAD_GL(PFNGLFRONTFACEPROC, glFrontFace);
    FL2D_LOAD_GL(PFNGLCULLFACEPROC, glCullFace);
    FL2D_LOAD_GL(PFNGLPIXELSTOREIPROC, glPixelStorei);
    FL2D_LOAD_GL(PFNGLDRAWELEMENTSPROC, glDrawElements);
    FL2D_LOAD_GL(PFNGLDRAWELEMENTSBASEVERTEXPROC, glDrawElementsBaseVertex);
    FL2D_LOAD_GL(PFNGLREADPIXELSPROC, glReadPixels);
    FL2D_LOAD_GL(PFNGLFINISHPROC, glFinish);

    FL2D_LOAD_GL(PFNGLGENTEXTURESPROC, glGenTextures);
    FL2D_LOAD_GL(PFNGLDELETETEXTURESPROC, glDeleteTextures);
    FL2D_LOAD_GL(PFNGLBINDTEXTUREPROC, glBindTexture);
    FL2D_LOAD_GL(PFNGLACTIVETEXTUREPROC, glActiveTexture);
    FL2D_LOAD_GL(PFNGLTEXIMAGE2DPROC, glTexImage2D);
    FL2D_LOAD_GL(PFNGLTEXPARAMETERIPROC, glTexParameteri);
    FL2D_LOAD_GL(PFNGLGETTEXLEVELPARAMETERIVPROC, glGetTexLevelParameteriv);
    FL2D_LOAD_GL(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap);
    FL2D_LOAD_GL(PFNGLBINDSAMPLERPROC, glBindSampler);

    FL2D_LOAD_GL(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays);
    FL2D_LOAD_GL(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays);
    FL2D_LOAD_GL(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray);
    FL2D_LOAD_GL(PFNGLGENBUFFERSPROC, glGenBuffers);
    FL2D_LOAD_GL(PFNGLDELETEBUFFERSPROC, glDeleteBuffers);
    FL2D_LOAD_GL(PFNGLBINDBUFFERPROC, glBindBuffer);
    FL2D_LOAD_GL(PFNGLBUFFERDATAPROC, glBufferData);
    FL2D_LOAD_GL(PFNGLBUFFERSUBDATAPROC, glBufferSubData);
    FL2D_LOAD_GL(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray);
    FL2D_LOAD_GL(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray);
    FL2D_LOAD_GL(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer);

    FL2D_LOAD_GL(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers);
    FL2D_LOAD_GL(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers);
    FL2D_LOAD_GL(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer);
    FL2D_LOAD_GL(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D);
    FL2D_LOAD_GL(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus);
    FL2D_LOAD_GL(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer);

    FL2D_LOAD_GL(PFNGLCREATESHADERPROC, glCreateShader);
    FL2D_LOAD_GL(PFNGLSHADERSOURCEPROC, glShaderSource);
    FL2D_LOAD_GL(PFNGLCOMPILESHADERPROC, glCompileShader);
    FL2D_LOAD_GL(PFNGLGETSHADERIVPROC, glGetShaderiv);
    FL2D_LOAD_GL(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog);
    FL2D_LOAD_GL(PFNGLDELETESHADERPROC, glDeleteShader);
    FL2D_LOAD_GL(PFNGLCREATEPROGRAMPROC, glCreateProgram);
    FL2D_LOAD_GL(PFNGLATTACHSHADERPROC, glAttachShader);
    FL2D_LOAD_GL(PFNGLDETACHSHADERPROC, glDetachShader);
    FL2D_LOAD_GL(PFNGLLINKPROGRAMPROC, glLinkProgram);
    FL2D_LOAD_GL(PFNGLGETPROGRAMIVPROC, glGetProgramiv);
    FL2D_LOAD_GL(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog);
    FL2D_LOAD_GL(PFNGLUSEPROGRAMPROC, glUseProgram);
    FL2D_LOAD_GL(PFNGLDELETEPROGRAMPROC, glDeleteProgram);
    FL2D_LOAD_GL(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation);
    FL2D_LOAD_GL(PFNGLUNIFORM1IPROC, glUniform1i);
    FL2D_LOAD_GL(PFNGLUNIFORM1FPROC, glUniform1f);
    FL2D_LOAD_GL(PFNGLUNIFORM4FPROC, glUniform4f);
    FL2D_LOAD_GL(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv);

    return 1;
}

#undef FL2D_LOAD_GL
