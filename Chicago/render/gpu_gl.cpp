// OpenGL 3.3, for cards and drivers without Vulkan
#include "render/gpu.hpp"

#ifdef __ANDROID__  // phones have OpenGL ES, not this

#include <stdexcept>

namespace chicago {

std::unique_ptr<Gpu> make_opengl(SDL_Window*, const std::string&) {
    throw std::runtime_error("OpenGL: not on Android");
}

}  // namespace chicago

#else

#include <GL/glcorearb.h>
#include <array>
#include <cstring>
#include <stdexcept>

namespace chicago {
namespace {

#define GL_CALLS(X)                                                                                        \
    X(PFNGLACTIVETEXTUREPROC, ActiveTexture) X(PFNGLATTACHSHADERPROC, AttachShader)                        \
    X(PFNGLBINDBUFFERPROC, BindBuffer) X(PFNGLBINDBUFFERBASEPROC, BindBufferBase)                          \
    X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) X(PFNGLBINDSAMPLERPROC, BindSampler)                      \
    X(PFNGLBINDTEXTUREPROC, BindTexture) X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray)                      \
    X(PFNGLBLENDFUNCSEPARATEPROC, BlendFuncSeparate) X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer)          \
    X(PFNGLBUFFERDATAPROC, BufferData) X(PFNGLBUFFERSUBDATAPROC, BufferSubData)                            \
    X(PFNGLCLEARPROC, Clear) X(PFNGLCLEARCOLORPROC, ClearColor) X(PFNGLCLEARDEPTHPROC, ClearDepth)         \
    X(PFNGLCOMPILESHADERPROC, CompileShader) X(PFNGLCOMPRESSEDTEXIMAGE2DPROC, CompressedTexImage2D)        \
    X(PFNGLCREATEPROGRAMPROC, CreateProgram) X(PFNGLCREATESHADERPROC, CreateShader)                        \
    X(PFNGLCULLFACEPROC, CullFace) X(PFNGLDELETEBUFFERSPROC, DeleteBuffers)                                \
    X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) X(PFNGLDELETEPROGRAMPROC, DeleteProgram)            \
    X(PFNGLDELETESAMPLERSPROC, DeleteSamplers) X(PFNGLDELETESHADERPROC, DeleteShader)                      \
    X(PFNGLDELETETEXTURESPROC, DeleteTextures) X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays)          \
    X(PFNGLDEPTHFUNCPROC, DepthFunc) X(PFNGLDEPTHMASKPROC, DepthMask) X(PFNGLDISABLEPROC, Disable)         \
    X(PFNGLDRAWARRAYSPROC, DrawArrays)                                                                     \
    X(PFNGLDRAWELEMENTSINSTANCEDBASEVERTEXPROC, DrawElementsInstancedBaseVertex)                           \
    X(PFNGLENABLEPROC, Enable) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray)                \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLFRONTFACEPROC, FrontFace)                \
    X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLGENERATEMIPMAPPROC, GenerateMipmap)                          \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X(PFNGLGENSAMPLERSPROC, GenSamplers)                      \
    X(PFNGLGENTEXTURESPROC, GenTextures) X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays)                      \
    X(PFNGLGETINTEGERVPROC, GetIntegerv) X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog)                  \
    X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog)                  \
    X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETSTRINGPROC, GetString)                                  \
    X(PFNGLGETUNIFORMBLOCKINDEXPROC, GetUniformBlockIndex)                                                 \
    X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) X(PFNGLLINKPROGRAMPROC, LinkProgram)                \
    X(PFNGLPIXELSTOREIPROC, PixelStorei) X(PFNGLREADPIXELSPROC, ReadPixels)                                \
    X(PFNGLSAMPLERPARAMETERFPROC, SamplerParameterf) X(PFNGLSAMPLERPARAMETERIPROC, SamplerParameteri)      \
    X(PFNGLSCISSORPROC, Scissor) X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLTEXIMAGE2DPROC, TexImage2D) \
    X(PFNGLTEXPARAMETERIPROC, TexParameteri) X(PFNGLUNIFORM1IPROC, Uniform1i)                              \
    X(PFNGLUNIFORM4FVPROC, Uniform4fv) X(PFNGLUNIFORMBLOCKBINDINGPROC, UniformBlockBinding)                \
    X(PFNGLUSEPROGRAMPROC, UseProgram) X(PFNGLVERTEXATTRIBDIVISORPROC, VertexAttribDivisor)                \
    X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) X(PFNGLVIEWPORTPROC, Viewport)

struct Calls {
#define X(type, name) type name = nullptr;
    GL_CALLS(X)
#undef X
    PFNGLCLIPCONTROLPROC ClipControl = nullptr;  // 4.5, or the extension
};

constexpr GLenum kBc1 = 0x83F1;  // GL_COMPRESSED_RGBA_S3TC_DXT1_EXT

struct Texture {
    GLuint name = 0;
    bool owned = true, smooth = false;
};

struct Target {
    GLuint color = 0, depth = 0, framebuffer = 0;
};

struct World {
    GLuint mesh = 0, actors = 0;  // vertex arrays
    GLuint vertices = 0, indices = 0, instances = 0, identity = 0, actor_vertices = 0, actor_indices = 0;
    GLuint frame = 0, surface = 0;  // uniform blocks
    GLuint program = 0;
    Target view, copy, preview;
    std::vector<Material> materials;
    std::vector<std::pair<GLuint, GLuint>> textures;  // texture and sampler
    std::uint32_t first_actor_material = 0;
    VkExtent2D size{};
    TextureId output = 0, preview_id = 0;
};

class OpenGl final : public Gpu {
public:
    OpenGl(SDL_Window* window, const std::string& shader_dir);
    ~OpenGl() override;
    const char* name() const override { return name_.c_str(); }
    bool block_compression() const override { return block_compression_; }
    std::vector<TextureId> add(std::span<const Pixels> pictures) override;
    void release(TextureId id) override;
    void create_world(const WorldMesh&, const std::string& shader_dir, VkExtent2D size, TextureId& output,
                      TextureId& preview) override;
    void resize_world(VkExtent2D size) override;
    void destroy_world() override;
    void draw(const Scene* scene, Color clear, std::span<const Quad> quads, const char* capture_path) override;
    void set_vsync(bool on) override { SDL_GL_SetSwapInterval(on ? 1 : 0); }
    VkExtent2D extent() const override { return extent_; }

private:
    GLuint program(const std::string& dir, const char* name) const;
    GLuint buffer(GLenum kind, const void* data, std::size_t bytes, GLenum usage) const;
    GLuint texture(GLint format, VkExtent2D size, GLenum layout, GLenum type) const;
    Target target(VkExtent2D size, bool depth) const;
    void destroy_target(Target& t) const;
    TextureId register_texture(Texture t);
    void begin(const Target& t, VkExtent2D size, const float* clear, bool depth_too) const;
    void draw_world(const Scene& scene, std::span<const Quad> quads);
    void draw_quads(std::span<const Quad> quads, bool world, VkExtent2D target);

    SDL_Window* window_;
    SDL_GLContext context_ = nullptr;
    Calls gl_;
    std::string name_;
    bool block_compression_ = false, zero_to_one_ = false;
    VkExtent2D extent_{};
    Target screen_;
    GLuint quad_program_ = 0, empty_ = 0, nearest_ = 0, linear_ = 0;
    std::array<GLint, 7> push_{};
    std::vector<Texture> textures_;
    std::vector<TextureId> free_ids_;
    std::unique_ptr<World> world_;
};

OpenGl::OpenGl(SDL_Window* window, const std::string& shader_dir) : window_(window) {
    context_ = SDL_GL_CreateContext(window);
    if (!context_) throw std::runtime_error(std::string("OpenGL 3.3: ") + SDL_GetError());
#define X(type, name)                                                               \
    gl_.name = reinterpret_cast<type>(SDL_GL_GetProcAddress("gl" #name));           \
    if (!gl_.name) throw std::runtime_error("OpenGL 3.3: the driver lacks gl" #name);
    GL_CALLS(X)
#undef X
    GLint major = 0, minor = 0;
    gl_.GetIntegerv(GL_MAJOR_VERSION, &major);
    gl_.GetIntegerv(GL_MINOR_VERSION, &minor);
    if (major > 4 || (major == 4 && minor >= 5) || SDL_GL_ExtensionSupported("GL_ARB_clip_control"))
        gl_.ClipControl = reinterpret_cast<PFNGLCLIPCONTROLPROC>(SDL_GL_GetProcAddress("glClipControl"));
    zero_to_one_ = gl_.ClipControl != nullptr;
    // depth from 0 to 1, as Vulkan: a reversed float buffer needs it to be of any use
    if (zero_to_one_) gl_.ClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    block_compression_ = SDL_GL_ExtensionSupported("GL_EXT_texture_compression_s3tc");
    name_ = std::string("OpenGL ") + reinterpret_cast<const char*>(gl_.GetString(GL_VERSION)) + " on " +
            reinterpret_cast<const char*>(gl_.GetString(GL_RENDERER));

    gl_.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl_.PixelStorei(GL_PACK_ALIGNMENT, 1);
    gl_.GenVertexArrays(1, &empty_);
    for (auto [sampler, filter] : {std::pair{&nearest_, GL_NEAREST}, std::pair{&linear_, GL_LINEAR}}) {
        gl_.GenSamplers(1, sampler);
        gl_.SamplerParameteri(*sampler, GL_TEXTURE_MIN_FILTER, filter);
        gl_.SamplerParameteri(*sampler, GL_TEXTURE_MAG_FILTER, filter);
        gl_.SamplerParameteri(*sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_.SamplerParameteri(*sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    quad_program_ = program(shader_dir, "quad");
    const char* names[]{"push.rect", "push.tint", "push.params", "push.box", "push.border", "push.src", "push.skew"};
    for (std::size_t i = 0; i < push_.size(); ++i) push_[i] = gl_.GetUniformLocation(quad_program_, names[i]);
    gl_.UseProgram(quad_program_);
    gl_.Uniform1i(gl_.GetUniformLocation(quad_program_, "image"), 0);
    SDL_GL_SetSwapInterval(1);
}

OpenGl::~OpenGl() {
    destroy_world();
    for (Texture& t : textures_)
        if (t.owned && t.name) gl_.DeleteTextures(1, &t.name);
    destroy_target(screen_);
    gl_.DeleteProgram(quad_program_);
    gl_.DeleteVertexArrays(1, &empty_);
    gl_.DeleteSamplers(1, &nearest_);
    gl_.DeleteSamplers(1, &linear_);
    SDL_GL_DestroyContext(context_);
}

GLuint OpenGl::program(const std::string& dir, const char* name) const {
    auto read = [&](const std::string& file) {
        std::size_t size = 0;
        void* text = SDL_LoadFile((dir + file).c_str(), &size);
        if (!text) throw std::runtime_error("missing shader " + dir + file);
        std::string out(static_cast<const char*>(text), size);
        SDL_free(text);
        return out;
    };
    const GLuint out = gl_.CreateProgram();
    for (auto [kind, suffix] : {std::pair{GL_VERTEX_SHADER, ".vert"}, std::pair{GL_FRAGMENT_SHADER, ".frag"}}) {
        std::string body = read(std::string(name) + suffix), source = "#version 330 core\n#define OPENGL\n";
        if (zero_to_one_) source += "#define ZERO_TO_ONE\n";
        // the lines for Vulkan's compiler go
        for (std::size_t at = 0; at < body.size();) {
            const std::size_t end = std::min(body.find('\n', at), body.size());
            const std::string line = body.substr(at, end - at);
            if (line.rfind("#include", 0) == 0) source += read("world.glsl");
            else if (line.rfind("#version", 0) != 0 && line.rfind("#extension", 0) != 0) source += line + '\n';
            at = end + 1;
        }
        const GLuint shader = gl_.CreateShader(GLenum(kind));
        const char* text = source.c_str();
        gl_.ShaderSource(shader, 1, &text, nullptr);
        gl_.CompileShader(shader);
        GLint ok = 0;
        gl_.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024]{};
            gl_.GetShaderInfoLog(shader, sizeof log, nullptr, log);
            throw std::runtime_error(std::string("OpenGL shader ") + name + suffix + ": " + log);
        }
        gl_.AttachShader(out, shader);
        gl_.DeleteShader(shader);
    }
    gl_.LinkProgram(out);
    GLint ok = 0;
    gl_.GetProgramiv(out, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        gl_.GetProgramInfoLog(out, sizeof log, nullptr, log);
        throw std::runtime_error(std::string("OpenGL program ") + name + ": " + log);
    }
    return out;
}

GLuint OpenGl::buffer(GLenum kind, const void* data, std::size_t bytes, GLenum usage) const {
    GLuint out = 0;
    gl_.GenBuffers(1, &out);
    gl_.BindBuffer(kind, out);
    gl_.BufferData(kind, GLsizeiptr(bytes), data, usage);
    return out;
}

GLuint OpenGl::texture(GLint format, VkExtent2D size, GLenum layout, GLenum type) const {
    GLuint out = 0;
    gl_.GenTextures(1, &out);
    gl_.ActiveTexture(GL_TEXTURE0);
    gl_.BindTexture(GL_TEXTURE_2D, out);
    gl_.TexImage2D(GL_TEXTURE_2D, 0, format, GLsizei(size.width), GLsizei(size.height), 0, layout, type, nullptr);
    gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return out;
}

Target OpenGl::target(VkExtent2D size, bool depth) const {
    Target t;
    t.color = texture(GL_RGBA8, size, GL_RGBA, GL_UNSIGNED_BYTE);
    gl_.GenFramebuffers(1, &t.framebuffer);
    gl_.BindFramebuffer(GL_FRAMEBUFFER, t.framebuffer);
    gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.color, 0);
    if (depth) {
        t.depth = texture(GL_DEPTH_COMPONENT32F, size, GL_DEPTH_COMPONENT, GL_FLOAT);
        gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t.depth, 0);
    }
    return t;
}

void OpenGl::destroy_target(Target& t) const {
    if (t.framebuffer) gl_.DeleteFramebuffers(1, &t.framebuffer);
    if (t.color) gl_.DeleteTextures(1, &t.color);
    if (t.depth) gl_.DeleteTextures(1, &t.depth);
    t = {};
}

TextureId OpenGl::register_texture(Texture t) {
    if (!free_ids_.empty()) {
        const TextureId id = free_ids_.back();
        free_ids_.pop_back();
        textures_[id] = t;
        return id;
    }
    textures_.push_back(t);
    return textures_.size() - 1;
}

std::vector<TextureId> OpenGl::add(std::span<const Pixels> pictures) {
    std::vector<TextureId> out;
    gl_.ActiveTexture(GL_TEXTURE0);
    for (const Pixels& p : pictures) {
        Texture t;
        t.smooth = p.smooth;
        gl_.GenTextures(1, &t.name);
        gl_.BindTexture(GL_TEXTURE_2D, t.name);
        if (p.bc1)
            gl_.CompressedTexImage2D(GL_TEXTURE_2D, 0, kBc1, GLsizei(p.width), GLsizei(p.height), 0, GLsizei(p.bytes),
                                     p.data);
        else
            gl_.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(p.width), GLsizei(p.height), 0, GL_RGBA,
                           GL_UNSIGNED_BYTE, p.data);
        if (p.mipmaps) gl_.GenerateMipmap(GL_TEXTURE_2D);
        else gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        out.push_back(register_texture(t));
    }
    return out;
}

void OpenGl::release(TextureId id) {
    Texture& t = textures_.at(id);
    if (t.owned && t.name) gl_.DeleteTextures(1, &t.name);
    t = {};
    free_ids_.push_back(id);
}

void OpenGl::create_world(const WorldMesh& mesh, const std::string& shader_dir, VkExtent2D size, TextureId& output,
                          TextureId& preview) {
    destroy_world();
    world_ = std::make_unique<World>();
    World& w = *world_;
    w.materials.assign(mesh.materials.begin(), mesh.materials.end());
    w.first_actor_material = mesh.first_actor_material;

    w.program = program(shader_dir, "world");
    gl_.UniformBlockBinding(w.program, gl_.GetUniformBlockIndex(w.program, "Frame"), 0);
    gl_.UniformBlockBinding(w.program, gl_.GetUniformBlockIndex(w.program, "Surface"), 1);
    gl_.UseProgram(w.program);
    const char* samplers[]{"first_texture", "fourth_texture", "screen_color", "screen_depth"};
    for (int i = 0; i < 4; ++i) gl_.Uniform1i(gl_.GetUniformLocation(w.program, samplers[i]), i);

    auto vertex_array = [&](GLuint& array, GLuint vertices, GLuint indices) {
        gl_.GenVertexArrays(1, &array);
        gl_.BindVertexArray(array);
        gl_.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, indices);
        gl_.BindBuffer(GL_ARRAY_BUFFER, vertices);
        const std::pair<GLint, std::size_t> parts[]{{3, offsetof(Vertex, position)}, {3, offsetof(Vertex, normal)},
                                                    {2, offsetof(Vertex, uv)}};
        for (GLuint i = 0; i < 3; ++i) {
            gl_.EnableVertexAttribArray(i);
            gl_.VertexAttribPointer(i, parts[i].first, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                    reinterpret_cast<const void*>(parts[i].second));
        }
        for (GLuint i = 3; i < 6; ++i) gl_.EnableVertexAttribArray(i), gl_.VertexAttribDivisor(i, 1);
    };
    gl_.BindVertexArray(empty_);  // so the buffers below join no other
    w.vertices = buffer(GL_ARRAY_BUFFER, mesh.vertices.data(), mesh.vertices.size_bytes(), GL_STATIC_DRAW);
    w.indices = buffer(GL_ARRAY_BUFFER, mesh.indices.data(), mesh.indices.size_bytes(), GL_STATIC_DRAW);
    w.instances = buffer(GL_ARRAY_BUFFER, mesh.instances.data(), mesh.instances.size_bytes(), GL_STATIC_DRAW);
    const Instance identity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
    w.identity = buffer(GL_ARRAY_BUFFER, &identity, sizeof identity, GL_STATIC_DRAW);
    w.actor_vertices = buffer(GL_ARRAY_BUFFER, nullptr, 16, GL_STREAM_DRAW);
    w.actor_indices = buffer(GL_ARRAY_BUFFER, nullptr, 16, GL_STREAM_DRAW);
    w.frame = buffer(GL_UNIFORM_BUFFER, nullptr, sizeof(FrameData), GL_STREAM_DRAW);
    w.surface = buffer(GL_UNIFORM_BUFFER, nullptr, sizeof(Material), GL_STREAM_DRAW);
    vertex_array(w.mesh, w.vertices, w.indices);
    vertex_array(w.actors, w.actor_vertices, w.actor_indices);

    for (const auto& [id, flags] : mesh.textures) {
        GLuint sampler = 0;
        gl_.GenSamplers(1, &sampler);
        const bool linear = flags & kTextureFilter, mips = flags & kTextureMipmaps;
        const GLint wrap = flags & kTextureRepeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        gl_.SamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER,
                              !mips ? (linear ? GL_LINEAR : GL_NEAREST)
                                    : (linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR));
        gl_.SamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
        gl_.SamplerParameteri(sampler, GL_TEXTURE_WRAP_S, wrap);
        gl_.SamplerParameteri(sampler, GL_TEXTURE_WRAP_T, wrap);
        w.textures.emplace_back(textures_.at(id).name, sampler);
    }

    w.size = size;
    w.view = target(size, true), w.copy = target(size, true), w.preview = target(kPreviewSize, true);
    Texture out;
    out.owned = false;
    out.name = w.view.color;
    w.output = output = register_texture(out);
    out.name = w.preview.color;
    w.preview_id = preview = register_texture(out);
}

void OpenGl::resize_world(VkExtent2D size) {
    if (!world_) return;
    World& w = *world_;
    destroy_target(w.view);
    destroy_target(w.copy);
    w.size = size;
    w.view = target(size, true), w.copy = target(size, true);
    textures_[w.output].name = w.view.color;
}

void OpenGl::destroy_world() {
    if (!world_) return;
    World& w = *world_;
    destroy_target(w.view);
    destroy_target(w.copy);
    destroy_target(w.preview);
    const GLuint buffers[]{w.vertices, w.indices, w.instances, w.identity, w.actor_vertices, w.actor_indices,
                           w.frame, w.surface};
    gl_.DeleteBuffers(8, buffers);
    gl_.DeleteVertexArrays(1, &w.mesh);
    gl_.DeleteVertexArrays(1, &w.actors);
    gl_.DeleteProgram(w.program);
    for (const auto& [name, sampler] : w.textures) gl_.DeleteSamplers(1, &sampler);
    for (TextureId id : {w.preview_id, w.output}) {
        textures_[id] = {};
        free_ids_.push_back(id);
    }
    world_.reset();
}

void OpenGl::begin(const Target& t, VkExtent2D size, const float* clear, bool depth_too) const {
    gl_.BindFramebuffer(GL_FRAMEBUFFER, t.framebuffer);
    gl_.Viewport(0, 0, GLsizei(size.width), GLsizei(size.height));
    gl_.Disable(GL_SCISSOR_TEST);
    if (!clear) return;
    gl_.ClearColor(clear[0], clear[1], clear[2], clear[3]);
    gl_.ClearDepth(0);  // reversed: 0 is farthest
    gl_.DepthMask(GL_TRUE);
    gl_.Clear(GL_COLOR_BUFFER_BIT | (depth_too ? GL_DEPTH_BUFFER_BIT : 0));
}

void OpenGl::draw_world(const Scene& scene, std::span<const Quad> quads) {
    World& w = *world_;
    gl_.BindVertexArray(empty_);
    auto fill = [&](GLenum kind, GLuint name, const void* data, std::size_t bytes) {
        gl_.BindBuffer(kind, name);
        gl_.BufferData(kind, GLsizeiptr(bytes), data, GL_STREAM_DRAW);
    };
    if (!scene.actor_vertices.empty()) {
        fill(GL_ARRAY_BUFFER, w.actor_vertices, scene.actor_vertices.data(), scene.actor_vertices.size_bytes());
        fill(GL_ARRAY_BUFFER, w.actor_indices, scene.actor_indices.data(), scene.actor_indices.size_bytes());
    }
    std::copy(scene.actor_materials.begin(), scene.actor_materials.end(),
              w.materials.begin() + w.first_actor_material);

    std::uint32_t current = ~0u;
    auto draws = [&](std::span<const Draw> list, bool actors) {
        if (list.empty()) return;
        gl_.BindVertexArray(actors ? w.actors : w.mesh);
        gl_.BindBuffer(GL_ARRAY_BUFFER, actors ? w.identity : w.instances);
        for (const Draw& d : list) {
            if (d.material != current) {
                current = d.material;
                const Material& m = w.materials[d.material];
                gl_.BindBuffer(GL_UNIFORM_BUFFER, w.surface);
                gl_.BufferData(GL_UNIFORM_BUFFER, sizeof(Material), &m, GL_STREAM_DRAW);
                for (const auto [unit, t] : {std::pair{0, m.tex[0]}, std::pair{1, m.tex[3]}}) {
                    if (t < 0 || std::size_t(t) >= w.textures.size()) continue;
                    gl_.ActiveTexture(GL_TEXTURE0 + GLenum(unit));
                    gl_.BindTexture(GL_TEXTURE_2D, w.textures[std::size_t(t)].first);
                    gl_.BindSampler(GLuint(unit), w.textures[std::size_t(t)].second);
                }
            }
            // no first instance before 4.2: the rows are pointed at instead
            const std::size_t first = actors ? 0 : std::size_t(d.first_instance) * sizeof(Instance);
            for (GLuint i = 0; i < 3; ++i)
                gl_.VertexAttribPointer(3 + i, 4, GL_FLOAT, GL_FALSE, sizeof(Instance),
                                        reinterpret_cast<const void*>(first + i * 16));
            if (d.cull_back) gl_.Enable(GL_CULL_FACE);
            else gl_.Disable(GL_CULL_FACE);
            gl_.DepthMask(d.depth_write ? GL_TRUE : GL_FALSE);
            gl_.DrawElementsInstancedBaseVertex(GL_TRIANGLES, GLsizei(d.index_count), GL_UNSIGNED_INT,
                                                reinterpret_cast<const void*>(std::size_t(d.first_index) * 4),
                                                GLsizei(d.instance_count), d.vertex_offset);
        }
    };
    auto camera = [&](const FrameData& frame) {
        fill(GL_UNIFORM_BUFFER, w.frame, &frame, sizeof frame);
        gl_.BindBufferBase(GL_UNIFORM_BUFFER, 0, w.frame);
        gl_.BindBufferBase(GL_UNIFORM_BUFFER, 1, w.surface);
    };
    auto world_state = [&](bool blend) {
        gl_.UseProgram(w.program);
        gl_.Enable(GL_DEPTH_TEST);
        gl_.DepthFunc(GL_GEQUAL);
        gl_.CullFace(GL_BACK);
        gl_.FrontFace(GL_CCW);  // Vulkan's clockwise: here rows count the other way
        if (blend) gl_.Enable(GL_BLEND);
        else gl_.Disable(GL_BLEND);
        gl_.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    };
    // the copies water reads, unbound while the first pass has nothing in them
    auto behind = [&](GLuint color, GLuint depth) {
        for (const auto [unit, name] : {std::pair{2, color}, std::pair{3, depth}}) {
            gl_.ActiveTexture(GL_TEXTURE0 + GLenum(unit));
            gl_.BindTexture(GL_TEXTURE_2D, name);
            gl_.BindSampler(GLuint(unit), nearest_);
        }
    };

    float sky[4]{0, 0, 0, 1};
    for (int c = 0; c < 3; ++c) sky[c] = 1.055f * std::pow(scene.frame->fog[c], 1 / 2.4f) - 0.055f;
    begin(w.view, w.size, sky, true);
    camera(*scene.frame);
    behind(0, 0);
    world_state(false);
    draws(scene.solid, false);
    draws(scene.actor_solid, true);

    // watter reads what is behind it
    gl_.BindFramebuffer(GL_READ_FRAMEBUFFER, w.view.framebuffer);
    gl_.BindFramebuffer(GL_DRAW_FRAMEBUFFER, w.copy.framebuffer);
    const GLint width = GLint(w.size.width), height = GLint(w.size.height);
    gl_.BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT,
                        GL_NEAREST);

    begin(w.view, w.size, nullptr, false);
    behind(w.copy.color, w.copy.depth);
    world_state(true);
    draws(scene.late, false);
    draws(scene.actor_late, true);
    behind(0, 0);

    if (std::any_of(quads.begin(), quads.end(), [](const Quad& q) { return q.world; }))
        draw_quads(quads, true, w.size);

    if (scene.preview) {
        const float clear[4]{};
        begin(w.preview, kPreviewSize, clear, true);
        camera(*scene.preview);
        current = ~0u;
        world_state(false);
        draws(scene.preview_draws, true);
    }
}

void OpenGl::draw_quads(std::span<const Quad> quads, bool world, VkExtent2D target) {
    gl_.UseProgram(quad_program_);
    gl_.BindVertexArray(empty_);
    gl_.Disable(GL_DEPTH_TEST);
    gl_.Disable(GL_CULL_FACE);
    gl_.Enable(GL_BLEND);
    gl_.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl_.Enable(GL_SCISSOR_TEST);
    gl_.ActiveTexture(GL_TEXTURE0);
    for (const Quad& q : quads) {
        Push push;
        Clip clip;
        if (!place_quad(q, world, world_ != nullptr, extent_, target, push, clip)) continue;
        gl_.Scissor(clip.x, clip.y, clip.w, clip.h);  // rows count from the top here
        const Texture& t = textures_.at(q.texture);
        gl_.BindTexture(GL_TEXTURE_2D, t.name);
        gl_.BindSampler(0, q.smooth || t.smooth ? linear_ : nearest_);
        const float* values[]{push.rect, push.tint, push.params, push.box, push.border, push.src, push.skew};
        for (std::size_t i = 0; i < push_.size(); ++i) gl_.Uniform4fv(push_[i], 1, values[i]);
        gl_.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
}

void OpenGl::draw(const Scene* scene, Color clear, std::span<const Quad> quads, const char* capture_path) {
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);
    if (width <= 0 || height <= 0) { SDL_Delay(20); return; }  // minimised
    if (std::uint32_t(width) != extent_.width || std::uint32_t(height) != extent_.height) {
        extent_ = {std::uint32_t(width), std::uint32_t(height)};
        destroy_target(screen_);
        screen_ = target(extent_, false);
    }
    if (world_ && scene) draw_world(*scene, quads);

    const float colour[4]{clear.r, clear.g, clear.b, clear.a};
    begin(screen_, extent_, colour, false);
    draw_quads(quads, false, extent_);
    gl_.Disable(GL_SCISSOR_TEST);

    if (capture_path) {
        std::vector<std::uint8_t> pixels(std::size_t(width) * std::size_t(height) * 4);
        gl_.ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
        SDL_Surface* shot = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels.data(), width * 4);
        const bool saved = shot && SDL_SavePNG(shot, capture_path);
        SDL_DestroySurface(shot);
        if (!saved) throw std::runtime_error(std::string("cannot save ") + capture_path);
    }

    gl_.BindFramebuffer(GL_READ_FRAMEBUFFER, screen_.framebuffer);
    gl_.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    gl_.BlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    SDL_GL_SwapWindow(window_);
}

}  // namespace

std::unique_ptr<Gpu> make_opengl(SDL_Window* window, const std::string& shader_dir) {
    return std::make_unique<OpenGl>(window, shader_dir);
}

}  // namespace chicago

#endif
