// Immediate GLES implementation of the subset used by video_gpu.c only.
// Commands execute on the window thread. CPU transfers are consumed before
// returning, so ring reuse needs no cycling or deferred fences.
#include "sources.inc"
#include <GLES3/gl3.h>
// Framebuffer blits ignore sampler swizzles. Upload video in native RGBA
// so nearest/linear blits and shader-based scaling see identical colors.
#define PAL_FRAME_TEXTURE SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM
#define PAL_FRAME_PIXELS SDL_PIXELFORMAT_RGBA32
extern SDL_Window *gpWindow;
struct SDL_GPUTexture
{
   GLuint id;
   GLenum fmt;
   int w, h;
};
struct SDL_GPUBuffer
{
   GLuint id;
};
struct SDL_GPUSampler
{
   GLuint id;
};
struct SDL_GPUShader
{
   GLuint id;
   int index;
};
struct SDL_GPUGraphicsPipeline
{
   GLuint id;
   int stride, count;
   bool blend, preserveAlpha;
   // HD sprites use locations 0 through 6, including the map fill coordinates.
   SDL_GPUVertexAttribute attr[7];
};
static struct
{
   SDL_GLContext ctx;
   GLuint fb[2], ubo[2], vao;
   SDL_GPUTexture *screen;
   SDL_GPUGraphicsPipeline *pipeline;
   bool present;
} es;

static SDL_GPUDevice *esInit(void)
{
   es.ctx = SDL_GL_CreateContext(gpWindow);
   if (!es.ctx)
      return NULL;
   SDL_GL_SetSwapInterval(1);
   glGenFramebuffers(2, es.fb);
   glGenBuffers(2, es.ubo);
   glGenVertexArrays(1, &es.vao);
   glBindVertexArray(es.vao);
   glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glDisable(GL_DITHER);
   return (SDL_GPUDevice *)&es;
}

static SDL_GPUTexture *esTexture(int w, int h, SDL_GPUTextureFormat format)
{
   SDL_GPUTexture *t = SDL_calloc(1, sizeof(*t));
   if (!t)
      return NULL;
   t->w = w;
   t->h = h;
   t->fmt = format == SDL_GPU_TEXTUREFORMAT_R8_UNORM     ? GL_RED
            : format == SDL_GPU_TEXTUREFORMAT_R8G8_UNORM ? GL_RG
                                                         : GL_RGBA;
   glGenTextures(1, &t->id);
   glBindTexture(GL_TEXTURE_2D, t->id);
   glTexStorage2D(GL_TEXTURE_2D, 1,
                  t->fmt == GL_RED  ? GL_R8
                  : t->fmt == GL_RG ? GL_RG8
                                    : GL_RGBA8,
                  w, h);
   if (glGetError() != GL_NO_ERROR)
   {
      glDeleteTextures(1, &t->id);
      SDL_free(t);
      SDL_SetError("GLES texture allocation failed %dx%d", w, h);
      return NULL;
   }
   return t;
}

static void esFreeTexture(SDL_GPUTexture *t)
{
   if (t)
   {
      glDeleteTextures(1, &t->id);
      SDL_free(t);
   }
}

static void esDestroy(void)
{
   esFreeTexture(es.screen);
   glDeleteBuffers(2, es.ubo);
   glDeleteFramebuffers(2, es.fb);
   glDeleteVertexArrays(1, &es.vao);
   SDL_GL_DestroyContext(es.ctx);
   SDL_zero(es);
}

static void esTarget(GLenum target, SDL_GPUTexture *t)
{
   glBindFramebuffer(target, es.fb[target == GL_READ_FRAMEBUFFER]);
   glFramebufferTexture2D(target, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->id, 0);
}

static bool esAcquire(SDL_Window *window, SDL_GPUTexture **out, Uint32 *w, Uint32 *h)
{
   int x, y;
   if (!SDL_GetWindowSizeInPixels(window, &x, &y))
      return false;
   if (w)
      *w = x;
   if (h)
      *h = y;
   *out = NULL;
   if (!x || !y)
      return true;
   if (!es.screen || es.screen->w != x || es.screen->h != y)
   {
      esFreeTexture(es.screen);
      es.screen = esTexture(x, y, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
   }
   *out = es.screen;
   es.present = (*out != NULL);
   return es.present;
}

static bool esSubmit(void)
{
   if (es.present)
   {
      int w = es.screen->w, h = es.screen->h;
      glDisable(GL_SCISSOR_TEST);
      esTarget(GL_READ_FRAMEBUFFER, es.screen);
      glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
      glBlitFramebuffer(0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
      es.present = false;
      return SDL_GL_SwapWindow(gpWindow);
   }
   glFlush();
   return true;
}

static SDL_GPUShader *esShader(const SDL_GPUShaderCreateInfo *info)
{
   for (int i = 0; i < SDL_arraysize(esSources); ++i)
   {
      if (esSources[i].key != info->code)
         continue;
      GLuint id = glCreateShader(info->stage == SDL_GPU_SHADERSTAGE_VERTEX ? GL_VERTEX_SHADER
                                                                           : GL_FRAGMENT_SHADER);
      glShaderSource(id, 1, &esSources[i].src, NULL);
      glCompileShader(id);
      GLint ok;
      glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
      SDL_GPUShader *s = ok ? SDL_malloc(sizeof(*s)) : NULL;
      if (!s)
      {
         char log[2048] = {0};
         glGetShaderInfoLog(id, sizeof(log), NULL, log);
         SDL_Log("GLES shader %d: %s", i, log);
         glDeleteShader(id);
         return NULL;
      }
      s->id = id;
      s->index = i;
      return s;
   }
   return NULL;
}

static SDL_GPUGraphicsPipeline *esPipeline(const SDL_GPUGraphicsPipelineCreateInfo *info)
{
   SDL_GPUGraphicsPipeline *p = SDL_calloc(1, sizeof(*p));
   if (!p)
      return NULL;
   if (info->vertex_input_state.num_vertex_attributes > SDL_arraysize(p->attr))
   {
      SDL_free(p);
      SDL_SetError("Too many GLES vertex attributes");
      return NULL;
   }
   p->id = glCreateProgram();
   glAttachShader(p->id, info->vertex_shader->id);
   glAttachShader(p->id, info->fragment_shader->id);
   glLinkProgram(p->id);
   GLint ok;
   glGetProgramiv(p->id, GL_LINK_STATUS, &ok);
   if (!ok)
   {
      char log[2048] = {0};
      glGetProgramInfoLog(p->id, sizeof(log), NULL, log);
      SDL_Log("GLES link: %s", log);
      glDeleteProgram(p->id);
      SDL_free(p);
      return NULL;
   }
   glUseProgram(p->id);
   for (int i = 0; i < 8; i++)
   {
      const char *name = esSources[info->fragment_shader->index].names[i];
      if (name)
         glUniform1i(glGetUniformLocation(p->id, name), i);
   }
   for (int i = 0; i < 2; i++)
   {
      GLuint block = glGetUniformBlockIndex(p->id, i ? "Params" : "Target");
      if (block != GL_INVALID_INDEX)
         glUniformBlockBinding(p->id, block, i);
   }
   const SDL_GPUColorTargetBlendState *blend = &info->target_info.color_target_descriptions[0].blend_state;
   p->blend = blend->enable_blend;
   // Glyph edges blend RGB but keep the HD surface's source tag in alpha.
   p->preserveAlpha = blend->src_alpha_blendfactor == SDL_GPU_BLENDFACTOR_ZERO &&
                      blend->dst_alpha_blendfactor == SDL_GPU_BLENDFACTOR_ONE;
   p->count = info->vertex_input_state.num_vertex_attributes;
   if (p->count)
   {
      p->stride = info->vertex_input_state.vertex_buffer_descriptions[0].pitch;
      SDL_memcpy(p->attr, info->vertex_input_state.vertex_attributes, p->count * sizeof(*p->attr));
   }
   return p;
}

static void esBind(SDL_GPUGraphicsPipeline *p)
{
   es.pipeline = p;
   glUseProgram(p->id);
   if (p->blend)
   {
      glEnable(GL_BLEND);
      glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                          p->preserveAlpha ? GL_ZERO : GL_ONE,
                          p->preserveAlpha ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
   }
   else
      glDisable(GL_BLEND);
   for (int i = p->count; i < (int)SDL_arraysize(p->attr); i++)
      glDisableVertexAttribArray(i);
}

static void esVertices(SDL_GPUBufferBinding *binding)
{
   glBindBuffer(GL_ARRAY_BUFFER, binding->buffer->id);
   for (int i = 0; i < es.pipeline->count; i++)
   {
      SDL_GPUVertexAttribute a = es.pipeline->attr[i];
      GLenum type = a.format == SDL_GPU_VERTEXELEMENTFORMAT_SHORT2   ? GL_SHORT
                    : a.format == SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4 ? GL_UNSIGNED_BYTE
                                                                     : GL_UNSIGNED_SHORT;
      glEnableVertexAttribArray(a.location);
      glVertexAttribIPointer(a.location, type == GL_UNSIGNED_BYTE ? 4 : 2, type,
                             es.pipeline->stride, (void *)(uintptr_t)(binding->offset + a.offset));
      glVertexAttribDivisor(a.location, 1);
   }
}

static void esUniform(int slot, const void *data, int size)
{
   glBindBuffer(GL_UNIFORM_BUFFER, es.ubo[slot]);
   glBufferData(GL_UNIFORM_BUFFER, (size + 15) & ~15, NULL, GL_STREAM_DRAW);
   glBufferSubData(GL_UNIFORM_BUFFER, 0, size, data);
   glBindBufferBase(GL_UNIFORM_BUFFER, slot, es.ubo[slot]);
}

static SDL_GPUBuffer *esBuffer(int bytes)
{
   SDL_GPUBuffer *b = SDL_malloc(sizeof(*b));
   if (!b)
      return NULL;
   glGenBuffers(1, &b->id);
   glBindBuffer(GL_ARRAY_BUFFER, b->id);
   glBufferData(GL_ARRAY_BUFFER, bytes, NULL, GL_STREAM_DRAW);
   return b;
}

static SDL_GPUSampler *esSampler(SDL_GPUFilter filter)
{
   SDL_GPUSampler *s = SDL_malloc(sizeof(*s));
   if (!s)
      return NULL;
   GLint mode = filter == SDL_GPU_FILTER_LINEAR ? GL_LINEAR : GL_NEAREST;
   glGenSamplers(1, &s->id);
   glSamplerParameteri(s->id, GL_TEXTURE_MIN_FILTER, mode);
   glSamplerParameteri(s->id, GL_TEXTURE_MAG_FILTER, mode);
   glSamplerParameteri(s->id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glSamplerParameteri(s->id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
   return s;
}

static void esSamplers(int first, const SDL_GPUTextureSamplerBinding *bindings, int count)
{
   for (int i = 0; i < count; i++)
   {
      glActiveTexture(GL_TEXTURE0 + first + i);
      glBindTexture(GL_TEXTURE_2D, bindings[i].texture->id);
      glBindSampler(first + i, bindings[i].sampler->id);
   }
}

static void esUpload(const SDL_GPUTextureTransferInfo *s, const SDL_GPUTextureRegion *d)
{
   glBindTexture(GL_TEXTURE_2D, d->texture->id);
   glPixelStorei(GL_UNPACK_ROW_LENGTH, s->pixels_per_row);
   glTexSubImage2D(GL_TEXTURE_2D, 0, d->x, d->y, d->w, d->h, d->texture->fmt, GL_UNSIGNED_BYTE,
                   (Uint8 *)s->transfer_buffer + s->offset);
   glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

static void esDownload(const SDL_GPUTextureRegion *s, const SDL_GPUTextureTransferInfo *d)
{
   // RGBA/UNSIGNED_BYTE is portable even for R8 attachments.
   esTarget(GL_READ_FRAMEBUFFER, s->texture);
   int channels = s->texture->fmt == GL_RED ? 1 : s->texture->fmt == GL_RG ? 2 : 4;
   int pitch = (d->pixels_per_row ? d->pixels_per_row : s->w) * channels;
   Uint8 *out = (Uint8 *)d->transfer_buffer + d->offset;
   Uint8 *pixels = SDL_malloc((size_t)s->w * s->h * 4);
   if (!pixels)
      TerminateOnError("GLES readback allocation failed");
   glReadPixels(s->x, s->y, s->w, s->h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
   for (int y = 0; y < s->h; y++)
   {
      Uint8 *row = pixels + y * s->w * 4;
      if (channels == 4)
         SDL_memcpy(out, row, s->w * 4);
      else
         for (int x = 0; x < s->w; x++)
            SDL_memcpy(out + x * channels, row + x * 4, channels);
      out += pitch;
   }
   SDL_free(pixels);
}

static void esCopy(const SDL_GPUTextureLocation *s, const SDL_GPUTextureLocation *d, int w, int h)
{
   esTarget(GL_READ_FRAMEBUFFER, s->texture);
   glBindTexture(GL_TEXTURE_2D, d->texture->id);
   glCopyTexSubImage2D(GL_TEXTURE_2D, 0, d->x, d->y, s->x, s->y, w, h);
}

static SDL_GPURenderPass *esBegin(const SDL_GPUColorTargetInfo *target)
{
   esTarget(GL_DRAW_FRAMEBUFFER, target->texture);
   glDisable(GL_SCISSOR_TEST);
   glViewport(0, 0, target->texture->w, target->texture->h);
   if (target->load_op == SDL_GPU_LOADOP_CLEAR)
      glClearBufferfv(GL_COLOR, 0, &target->clear_color.r);
   return (SDL_GPURenderPass *)&es;
}

static void esBlit(const SDL_GPUBlitInfo *b)
{
   SDL_GPUBlitRegion s = b->source, d = b->destination;
   glDisable(GL_SCISSOR_TEST);
   esTarget(GL_READ_FRAMEBUFFER, s.texture);
   esTarget(GL_DRAW_FRAMEBUFFER, d.texture);
   glClearBufferfv(GL_COLOR, 0, &b->clear_color.r);
   glBlitFramebuffer(s.x, s.y, s.x + s.w, s.y + s.h, d.x, d.y, d.x + d.w, d.y + d.h,
                     GL_COLOR_BUFFER_BIT,
                     b->filter == SDL_GPU_FILTER_LINEAR ? GL_LINEAR : GL_NEAREST);
}

static void esReleaseGPUBuffer(SDL_GPUBuffer *b)
{
   if (!b) return;
   glDeleteBuffers(1, &b->id);
   SDL_free(b);
}

static void esReleaseGPUShader(SDL_GPUShader *s)
{
   if (!s) return;
   glDeleteShader(s->id);
   SDL_free(s);
}

static void esReleaseGPUGraphicsPipeline(SDL_GPUGraphicsPipeline *p)
{
   if (!p) return;
   glDeleteProgram(p->id);
   SDL_free(p);
}

static void esReleaseGPUSampler(SDL_GPUSampler *s)
{
   if (!s) return;
   glDeleteSamplers(1, &s->id);
   SDL_free(s);
}

static void esUploadToGPUBuffer(const SDL_GPUTransferBufferLocation *s, const SDL_GPUBufferRegion *d)
{
   glBindBuffer(GL_ARRAY_BUFFER, d->buffer->id);
   glBufferSubData(GL_ARRAY_BUFFER, d->offset, d->size, (Uint8 *)s->transfer_buffer + s->offset);
}

static void esSetGPUScissor(const SDL_Rect *r)
{
   glEnable(GL_SCISSOR_TEST);
   glScissor(r->x, r->y, r->w, r->h);
}

// A live ES context owns every handle until esDestroy. Otherwise pass the
// original call and opaque handles through to SDL GPU (Vulkan).
#define GPU_ROUTE(native, local) (es.ctx ? (local) : (native))
#define SDL_GetGPUDeviceDriver(d) GPU_ROUTE(SDL_GetGPUDeviceDriver(d), "GLES 3.0")
#define SDL_GetGPUShaderFormats(d) GPU_ROUTE(SDL_GetGPUShaderFormats(d), SDL_GPU_SHADERFORMAT_SPIRV)
#define SDL_DestroyGPUDevice(d) GPU_ROUTE(SDL_DestroyGPUDevice(d), esDestroy())
#define SDL_ClaimWindowForGPUDevice(d, w) GPU_ROUTE(SDL_ClaimWindowForGPUDevice(d, w), (SDL_GL_GetCurrentWindow() == (w)))
#define SDL_ReleaseWindowFromGPUDevice(d, w) GPU_ROUTE(SDL_ReleaseWindowFromGPUDevice(d, w), ((void)0))
#define SDL_GetGPUSwapchainTextureFormat(d, w) GPU_ROUTE(SDL_GetGPUSwapchainTextureFormat(d, w), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM)
#define SDL_WaitAndAcquireGPUSwapchainTexture(c, w, t, x, y) GPU_ROUTE(SDL_WaitAndAcquireGPUSwapchainTexture(c, w, t, x, y), esAcquire(w, t, x, y))
#define SDL_AcquireGPUCommandBuffer(d) GPU_ROUTE(SDL_AcquireGPUCommandBuffer(d), ((SDL_GPUCommandBuffer *)&es))
#define SDL_SubmitGPUCommandBuffer(c) GPU_ROUTE(SDL_SubmitGPUCommandBuffer(c), esSubmit())
#define SDL_CancelGPUCommandBuffer(c) GPU_ROUTE((void)SDL_CancelGPUCommandBuffer(c), ((void)0))
#define SDL_SubmitGPUCommandBufferAndAcquireFence(c) GPU_ROUTE(SDL_SubmitGPUCommandBufferAndAcquireFence(c), (esSubmit() ? (SDL_GPUFence *)&es : NULL))
#define SDL_WaitForGPUFences(...) GPU_ROUTE((void)SDL_WaitForGPUFences(__VA_ARGS__), glFinish())
#define SDL_WaitForGPUIdle(d) GPU_ROUTE((void)SDL_WaitForGPUIdle(d), glFinish())
#define SDL_ReleaseGPUFence(d, f) GPU_ROUTE(SDL_ReleaseGPUFence(d, f), ((void)0))
#define SDL_CreateGPUShader(d, i) GPU_ROUTE(SDL_CreateGPUShader(d, i), esShader(i))
#define SDL_CreateGPUGraphicsPipeline(d, i) GPU_ROUTE(SDL_CreateGPUGraphicsPipeline(d, i), esPipeline(i))
#define SDL_CreateGPUTexture(d, i) GPU_ROUTE(SDL_CreateGPUTexture(d, i), esTexture((i)->width, (i)->height, (i)->format))
#define SDL_CreateGPUSampler(d, i) GPU_ROUTE(SDL_CreateGPUSampler(d, i), esSampler((i)->min_filter))
#define SDL_CreateGPUTransferBuffer(d, i) GPU_ROUTE(SDL_CreateGPUTransferBuffer(d, i), ((SDL_GPUTransferBuffer *)SDL_malloc((i)->size)))
#define SDL_CreateGPUBuffer(d, i) GPU_ROUTE(SDL_CreateGPUBuffer(d, i), esBuffer((i)->size))
#define SDL_ReleaseGPUTexture(d, t) GPU_ROUTE(SDL_ReleaseGPUTexture(d, t), esFreeTexture(t))
#define SDL_ReleaseGPUTransferBuffer(d, t) GPU_ROUTE(SDL_ReleaseGPUTransferBuffer(d, t), SDL_free(t))
#define SDL_ReleaseGPUBuffer(d, b) GPU_ROUTE(SDL_ReleaseGPUBuffer(d, b), esReleaseGPUBuffer(b))
#define SDL_ReleaseGPUShader(d, s) GPU_ROUTE(SDL_ReleaseGPUShader(d, s), esReleaseGPUShader(s))
#define SDL_ReleaseGPUGraphicsPipeline(d, p) GPU_ROUTE(SDL_ReleaseGPUGraphicsPipeline(d, p), esReleaseGPUGraphicsPipeline(p))
#define SDL_ReleaseGPUSampler(d, s) GPU_ROUTE(SDL_ReleaseGPUSampler(d, s), esReleaseGPUSampler(s))
#define SDL_MapGPUTransferBuffer(d, t, c) GPU_ROUTE(SDL_MapGPUTransferBuffer(d, t, c), ((void *)(t)))
#define SDL_UnmapGPUTransferBuffer(d, t) GPU_ROUTE(SDL_UnmapGPUTransferBuffer(d, t), ((void)0))
#define SDL_BeginGPUCopyPass(c) GPU_ROUTE(SDL_BeginGPUCopyPass(c), ((SDL_GPUCopyPass *)(c)))
#define SDL_EndGPUCopyPass(c) GPU_ROUTE(SDL_EndGPUCopyPass(c), ((void)(c)))
#define SDL_UploadToGPUTexture(c, s, d, b) GPU_ROUTE(SDL_UploadToGPUTexture(c, s, d, b), esUpload(s, d))
#define SDL_DownloadFromGPUTexture(c, s, d) GPU_ROUTE(SDL_DownloadFromGPUTexture(c, s, d), esDownload(s, d))
#define SDL_CopyGPUTextureToTexture(c, s, d, w, h, z, b) GPU_ROUTE(SDL_CopyGPUTextureToTexture(c, s, d, w, h, z, b), esCopy(s, d, w, h))
#define SDL_UploadToGPUBuffer(c, s, d, b) GPU_ROUTE(SDL_UploadToGPUBuffer(c, s, d, b), esUploadToGPUBuffer(s, d))
#define SDL_BeginGPURenderPass(c, t, n, d) GPU_ROUTE(SDL_BeginGPURenderPass(c, t, n, d), ((void)(c), esBegin(t)))
#define SDL_EndGPURenderPass(p) GPU_ROUTE(SDL_EndGPURenderPass(p), ((void)(p)))
#define SDL_BindGPUGraphicsPipeline(p, g) GPU_ROUTE(SDL_BindGPUGraphicsPipeline(p, g), esBind(g))
#define SDL_BindGPUFragmentSamplers(p, i, s, n) GPU_ROUTE(SDL_BindGPUFragmentSamplers(p, i, s, n), esSamplers(i, s, n))
#define SDL_BindGPUVertexBuffers(p, i, b, n) GPU_ROUTE(SDL_BindGPUVertexBuffers(p, i, b, n), esVertices(b))
#define SDL_PushGPUFragmentUniformData(c, i, d, n) GPU_ROUTE(SDL_PushGPUFragmentUniformData(c, i, d, n), esUniform(1, d, n))
#define SDL_PushGPUVertexUniformData(c, i, d, n) GPU_ROUTE(SDL_PushGPUVertexUniformData(c, i, d, n), esUniform(0, d, n))
#define SDL_SetGPUViewport(p, v) GPU_ROUTE(SDL_SetGPUViewport(p, v), glViewport((v)->x, (v)->y, (v)->w, (v)->h))
#define SDL_SetGPUScissor(p, r) GPU_ROUTE(SDL_SetGPUScissor(p, r), esSetGPUScissor(r))
#define SDL_DrawGPUPrimitives(p, n, count, f, i) GPU_ROUTE(SDL_DrawGPUPrimitives(p, n, count, f, i), glDrawArraysInstanced((n) == 4 ? GL_TRIANGLE_STRIP : GL_TRIANGLES, f, n, count))
#define SDL_BlitGPUTexture(c, b) GPU_ROUTE(SDL_BlitGPUTexture(c, b), esBlit(b))
