#include <CCADCore/backends/opengl.hpp>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>

namespace CCADCore {
namespace {
using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLsizeiptr = std::ptrdiff_t;
using GLboolean = unsigned char;
constexpr GLenum vertex_shader = 0x8B31, fragment_shader = 0x8B30, compile_status = 0x8B81,
                 link_status = 0x8B82, array_buffer = 0x8892, dynamic_draw = 0x88E8,
                 float_type = 0x1406, triangles = 0x0004, color_buffer_bit = 0x00004000,
                 blend = 0x0BE2, src_alpha = 0x0302, one_minus_src_alpha = 0x0303,
                 depth_test = 0x0B71, cull_face = 0x0B44, scissor_test = 0x0C11;
} // namespace
#if defined(_WIN32)
#define CCORE_GL_CALL __stdcall
#else
#define CCORE_GL_CALL
#endif
struct OpenGLBackend::Impl {
#define GL_PROC(ret, name, ...)                                                                    \
    using name##Fn = ret(CCORE_GL_CALL *)(__VA_ARGS__);                                          \
    name##Fn name{};
    GL_PROC(void, Viewport, GLint, GLint, GLsizei, GLsizei)
    GL_PROC(void, ClearColor, float, float, float, float)
    GL_PROC(void, Clear, GLenum)
    GL_PROC(void, Enable, GLenum)
    GL_PROC(void, Disable, GLenum)
    GL_PROC(void, BlendFunc, GLenum, GLenum)
    GL_PROC(GLuint, CreateShader, GLenum)
    GL_PROC(void, ShaderSource, GLuint, GLsizei, const char *const *, const GLint *)
    GL_PROC(void, CompileShader, GLuint)
    GL_PROC(void, GetShaderiv, GLuint, GLenum, GLint *)
    GL_PROC(void, DeleteShader, GLuint)
    GL_PROC(GLuint, CreateProgram)
    GL_PROC(void, AttachShader, GLuint, GLuint)
    GL_PROC(void, LinkProgram, GLuint)
    GL_PROC(void, GetProgramiv, GLuint, GLenum, GLint *)
    GL_PROC(void, DeleteProgram, GLuint)
    GL_PROC(void, UseProgram, GLuint)
    GL_PROC(void, GenVertexArrays, GLsizei, GLuint *)
    GL_PROC(void, BindVertexArray, GLuint)
    GL_PROC(void, DeleteVertexArrays, GLsizei, const GLuint *)
    GL_PROC(void, GenBuffers, GLsizei, GLuint *)
    GL_PROC(void, BindBuffer, GLenum, GLuint)
    GL_PROC(void, BufferData, GLenum, GLsizeiptr, const void *, GLenum)
    GL_PROC(void, DeleteBuffers, GLsizei, const GLuint *)
    GL_PROC(void, EnableVertexAttribArray, GLuint)
    GL_PROC(void, VertexAttribPointer, GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)
    GL_PROC(GLint, GetUniformLocation, GLuint, const char *)
    GL_PROC(void, Uniform4f, GLint, float, float, float, float)
    GL_PROC(void, DrawArrays, GLenum, GLint, GLsizei)
#undef GL_PROC
    GLuint program = 0, vao = 0, vbo = 0;
    GLint color = -1;
    int width = 0, height = 0;
    template <typename T> void load(T &fn, OpenGLBackend::ProcAddress get, const char *name) {
        fn = reinterpret_cast<T>(get(name));
        if (!fn)
            throw std::runtime_error(std::string("Missing OpenGL function ") + name);
    }
    explicit Impl(OpenGLBackend::ProcAddress get) {
        if (!get)
            throw std::invalid_argument("OpenGL procedure loader is null");
#define LOAD(name) load(name, get, "gl" #name)
        LOAD(Viewport);
        LOAD(ClearColor);
        LOAD(Clear);
        LOAD(Enable);
        LOAD(Disable);
        LOAD(BlendFunc);
        LOAD(CreateShader);
        LOAD(ShaderSource);
        LOAD(CompileShader);
        LOAD(GetShaderiv);
        LOAD(DeleteShader);
        LOAD(CreateProgram);
        LOAD(AttachShader);
        LOAD(LinkProgram);
        LOAD(GetProgramiv);
        LOAD(DeleteProgram);
        LOAD(UseProgram);
        LOAD(GenVertexArrays);
        LOAD(BindVertexArray);
        LOAD(DeleteVertexArrays);
        LOAD(GenBuffers);
        LOAD(BindBuffer);
        LOAD(BufferData);
        LOAD(DeleteBuffers);
        LOAD(EnableVertexAttribArray);
        LOAD(VertexAttribPointer);
        LOAD(GetUniformLocation);
        LOAD(Uniform4f);
        LOAD(DrawArrays);
#undef LOAD
        const char *vs = "#version 330 core\nlayout(location=0) in vec2 p; void "
                         "main(){gl_Position=vec4(p,0,1);}";
        const char *fs =
            "#version 330 core\nuniform vec4 color; out vec4 frag; void main(){frag=color;}";
        GLuint v = shader(vertex_shader, vs), f = 0;
        try {
            f = shader(fragment_shader, fs);
            program = CreateProgram();
            AttachShader(program, v);
            AttachShader(program, f);
            LinkProgram(program);
            GLint ok = 0;
            GetProgramiv(program, link_status, &ok);
            if (!ok)
                throw std::runtime_error("OpenGL program link failed");
        } catch (...) {
            DeleteShader(v);
            if (f)
                DeleteShader(f);
            if (program)
                DeleteProgram(program);
            throw;
        }
        DeleteShader(v);
        DeleteShader(f);
        color = GetUniformLocation(program, "color");
        GenVertexArrays(1, &vao);
        GenBuffers(1, &vbo);
        BindVertexArray(vao);
        BindBuffer(array_buffer, vbo);
        EnableVertexAttribArray(0);
        VertexAttribPointer(0, 2, float_type, 0, 0, nullptr);
    }
    GLuint shader(GLenum type, const char *source) {
        GLuint s = CreateShader(type);
        ShaderSource(s, 1, &source, nullptr);
        CompileShader(s);
        GLint ok = 0;
        GetShaderiv(s, compile_status, &ok);
        if (!ok) {
            DeleteShader(s);
            throw std::runtime_error("OpenGL shader compilation failed");
        }
        return s;
    }
    ~Impl() {
        if (vbo)
            DeleteBuffers(1, &vbo);
        if (vao)
            DeleteVertexArrays(1, &vao);
        if (program)
            DeleteProgram(program);
    }
};
OpenGLBackend::OpenGLBackend(ProcAddress loader) : impl_(new Impl(loader)) {}
OpenGLBackend::~OpenGLBackend() = default;
void OpenGLBackend::begin_frame(int w, int h, Color c) {
    impl_->width = w;
    impl_->height = h;
    if (w <= 0 || h <= 0)
        return;
    impl_->Disable(scissor_test);
    impl_->Disable(depth_test);
    impl_->Disable(cull_face);
    impl_->Viewport(0, 0, w, h);
    impl_->ClearColor(c.r, c.g, c.b, c.a);
    impl_->Clear(color_buffer_bit);
    impl_->Enable(blend);
    impl_->BlendFunc(src_alpha, one_minus_src_alpha);
}
void OpenGLBackend::draw_line(Point a, Point b, Color c, float width) {
    auto &gl = *impl_;
    if (gl.width <= 0 || gl.height <= 0 || width <= 0)
        return;
    const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
    if (length == 0)
        return;
    const double nx = -dy / length * width / 2, ny = dx / length * width / 2;
    const auto x = [&](double p) { return static_cast<float>(2 * p / gl.width - 1); };
    const auto y = [&](double p) { return static_cast<float>(1 - 2 * p / gl.height); };
    const float verts[] = {x(a.x + nx), y(a.y + ny), x(a.x - nx), y(a.y - ny),
                           x(b.x + nx), y(b.y + ny), x(b.x + nx), y(b.y + ny),
                           x(a.x - nx), y(a.y - ny), x(b.x - nx), y(b.y - ny)};
    gl.UseProgram(gl.program);
    gl.Uniform4f(gl.color, c.r, c.g, c.b, c.a);
    gl.BindVertexArray(gl.vao);
    gl.BindBuffer(array_buffer, gl.vbo);
    gl.BufferData(array_buffer, sizeof(verts), verts, dynamic_draw);
    gl.DrawArrays(triangles, 0, 6);
}
void OpenGLBackend::end_frame() {}
} // namespace CCADCore
