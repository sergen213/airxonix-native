#include "opengl/shaders.h"
#include <string_view>
#include "core/log.h"

namespace axy::render::opengl {
namespace {
#include "gl_shader_files.inc"
struct Variant { const char *name, *file, *definitions; };
Variant variant(Shader s) {
    switch (s) {
#define X(name, file, definitions) case Shader::name: return {#name, file, definitions};
#include "gl_shader_list.inc"
#undef X
    default: return {"", "", ""};
    }
}
std::string_view text_of(std::string_view path) {
    path = path.substr(path.rfind('/') + 1);
    for (const auto& [name, text] : kFiles) if (path == name) return text;
    return {};
}
// Resolves #include, which OpenGL does not know, and drops the lines meant for the Vulkan compiler.
void expand(std::string_view text, std::string& out) {
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size() - 1) + 1;
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(end);
        if (line.starts_with("#include")) {
            const size_t a = line.find('"') + 1;
            expand(text_of(line.substr(a, line.find('"', a) - a)), out);
        } else if (!line.starts_with("#version") && !line.starts_with("#extension GL_GOOGLE")) out += line;
    }
}
} // namespace

GLuint compile(Shader s) {
    const Variant v = variant(s);
    const std::string_view file = v.file;
    std::string source = "#version 450 core\n#define OPENGL\n";
    for (std::string_view d = v.definitions; !d.empty();) { // NAME or NAME=VALUE, separated by commas
        const std::string_view one = d.substr(0, d.find(','));
        d.remove_prefix(std::min(one.size() + 1, d.size()));
        const size_t equal = one.find('=');
        ((source += "#define ") += one.substr(0, equal)) += ' ';
        (source += equal == one.npos ? "1" : one.substr(equal + 1)) += '\n';
    }
    expand(text_of(file), source);
    const GLuint made = glCreateShader(file.ends_with(".vert") ? GL_VERTEX_SHADER : file.ends_with(".frag") ? GL_FRAGMENT_SHADER : GL_COMPUTE_SHADER);
    const char* text = source.c_str();
    glShaderSource(made, 1, &text, nullptr);
    glCompileShader(made);
    GLint ok = 0;
    glGetShaderiv(made, GL_COMPILE_STATUS, &ok);
    if (ok) return made;
    char why[2048]{};
    glGetShaderInfoLog(made, sizeof why, nullptr, why);
    log::error(log::Cat::Renderer, "shader {} does not compile: {}", v.name, why);
    glDeleteShader(made);
    return 0;
}
GLuint link(Shader first, Shader second) {
    const GLuint a = compile(first), b = second == Shader::Count ? 0 : compile(second);
    GLuint program = 0;
    if (a && (b || second == Shader::Count)) {
        program = glCreateProgram();
        glAttachShader(program, a);
        if (b) glAttachShader(program, b);
        glLinkProgram(program);
        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            char why[2048]{};
            glGetProgramInfoLog(program, sizeof why, nullptr, why);
            log::error(log::Cat::Renderer, "shaders {} and {} do not link: {}", variant(first).name, variant(second).name, why);
            glDeleteProgram(program);
            program = 0;
        }
    }
    glDeleteShader(a);
    glDeleteShader(b);
    return program;
}
} // namespace axy::render::opengl
