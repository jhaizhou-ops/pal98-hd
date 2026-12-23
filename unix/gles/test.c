#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#define TerminateOnError(s) abort()
#include "../../video_gpu_hd_shaders.h"
#include "../../video_gpu_shaders.h"
#include "../../video_gpu_upscale_shaders.h"
#include "gles.inc"
#include "handheld.h"
SDL_Window *gpWindow;

static SDL_GPUShader *compile(const unsigned char *code, bool vertex)
{
   SDL_GPUShaderCreateInfo info = {
       .code = code, .stage = vertex ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT};
   return esShader(&info);
}

static void testVideoBlit(void)
{
   SDL_GPUTexture *video = esTexture(1, 1, PAL_FRAME_TEXTURE);
   SDL_GPUTexture *dst = esTexture(2, 2, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
   Uint8 red[] = {255, 0, 0, 255}, packed[4], actual[16];
   assert(SDL_ConvertPixels(1, 1, SDL_PIXELFORMAT_RGBA32, red, 4, PAL_FRAME_PIXELS, packed, 4));
   SDL_GPUTextureRegion pixel = {.texture = video, .w = 1, .h = 1};
   SDL_GPUTextureTransferInfo transfer = {.transfer_buffer = (void *)packed};
   esUpload(&transfer, &pixel);
   SDL_GPUBlitInfo blit = {0};
   blit.source.texture = video;
   blit.source.w = blit.source.h = 1;
   blit.destination.texture = pixel.texture = dst;
   blit.destination.w = blit.destination.h = pixel.w = pixel.h = 2;
   transfer.transfer_buffer = (void *)actual;
   for (int i = 0; i < 2; i++)
   {
      blit.filter = i ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
      esBlit(&blit);
      esDownload(&pixel, &transfer);
      assert(glGetError() == GL_NO_ERROR);
      for (int j = 0; j < 4; j++)
         assert(!memcmp(actual + j * 4, red, 4));
   }
   esFreeTexture(video);
   esFreeTexture(dst);
}

int main(void)
{
   unsigned held = 0;
   assert(!PAL_ExitChord(&held, SDL_GAMEPAD_BUTTON_BACK, true));
   assert(!PAL_ExitChord(&held, SDL_GAMEPAD_BUTTON_BACK, false));
   assert(!PAL_ExitChord(&held, SDL_GAMEPAD_BUTTON_START, true));
   assert(!PAL_ExitChord(&held, SDL_GAMEPAD_BUTTON_SOUTH, true));
   assert(PAL_ExitChord(&held, SDL_GAMEPAD_BUTTON_BACK, true));
   assert(!PAL_ExitChord(&held, SDL_GAMEPAD_BUTTON_START, false));
   assert(PAL_ExitChord(&held, SDL_GAMEPAD_BUTTON_START, true));

   for (unsigned flags = 0; flags < 4; flags++)
      for (unsigned button = 0; button < 256; button++)
      {
         unsigned expected = button;
         if ((button <= 1 && (flags & 1)) || ((button == 2 || button == 3) && (flags & 2)))
            expected ^= 1;
         assert(PAL_HandheldButton(button, flags & 1, flags & 2) == expected);
      }
   assert(SDL_Init(SDL_INIT_VIDEO));
   SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
   SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
   SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
   gpWindow = SDL_CreateWindow("test", 64, 64, SDL_WINDOW_OPENGL);
   if (!gpWindow || !esInit())
   {
      fprintf(stderr, "%s\n", SDL_GetError());
      return 1;
   }
   printf("%s %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
   testVideoBlit();
   puts("video colors (nearest and linear) OK");
   int failures = 0;
   SDL_GPUGraphicsPipeline *palette = NULL, *hd = NULL;
   for (int i = 0; i < SDL_arraysize(esSources); i++)
   {
      const unsigned char *code = esSources[i].key;
      if (code == fullscreen_vert_spv || code == sprite_vert_spv || code == sprite_hd_vert_spv)
         continue;
      SDL_GPUColorTargetDescription target = {0};
      SDL_GPUGraphicsPipelineCreateInfo info = {0};
      info.target_info.color_target_descriptions = &target;
      bool glyph = code == glyph_edge_frag_spv;
      bool hdSprite = code == sprite_hd_frag_spv || glyph;
      info.vertex_shader = compile(code == sprite_frag_spv ? sprite_vert_spv
                                   : hdSprite                ? sprite_hd_vert_spv
                                                           : fullscreen_vert_spv,
                                   true);
      info.fragment_shader = compile(code, false);
      // Linking alone misses a rejected HD instance layout during game startup.
      SDL_GPUVertexAttribute attrs[7] = {0};
      SDL_GPUVertexBufferDescription buffer = {.pitch = SDL_arraysize(attrs) * 4};
      if (hdSprite)
      {
         for (int j = 0; j < (int)SDL_arraysize(attrs); ++j)
         {
            attrs[j].location = j;
            attrs[j].offset = j * 4;
            attrs[j].format = j == 0 ? SDL_GPU_VERTEXELEMENTFORMAT_SHORT2
                              : j == 3 ? SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4
                                       : SDL_GPU_VERTEXELEMENTFORMAT_USHORT2;
         }
         info.vertex_input_state.vertex_buffer_descriptions = &buffer;
         info.vertex_input_state.num_vertex_buffers = 1;
         info.vertex_input_state.vertex_attributes = attrs;
         info.vertex_input_state.num_vertex_attributes = SDL_arraysize(attrs);
      }
      if (glyph)
      {
         target.blend_state.enable_blend = true;
         target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
         target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
      }
      SDL_GPUGraphicsPipeline *p =
          info.vertex_shader && info.fragment_shader ? esPipeline(&info) : NULL;
      if (!p)
         failures++;
      else if (glyph)
      {
         esBind(p);
         GLint src, dst;
         glGetIntegerv(GL_BLEND_SRC_ALPHA, &src);
         glGetIntegerv(GL_BLEND_DST_ALPHA, &dst);
         assert(glIsEnabled(GL_BLEND) && src == GL_ZERO && dst == GL_ONE);
      }
      if (code == palette_frag_spv)
         palette = p;
      if (code == present_hd_frag_spv)
         hd = p;
   }
   if (failures)
      return failures;
   assert(palette && hd);
   SDL_GPUTexture *idx = esTexture(2, 2, SDL_GPU_TEXTUREFORMAT_R8_UNORM);
   SDL_GPUTexture *pal = esTexture(256, 1, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
   SDL_GPUTexture *out = esTexture(2, 2, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
   Uint8 indices[] = {0, 1, 1, 0}, colors[1024] = {255, 0, 0, 255, 0, 255, 0, 255};
   SDL_GPUTextureTransferInfo src = {.transfer_buffer = (void *)indices};
   SDL_GPUTextureRegion region = {.texture = idx, .w = 2, .h = 2};
   esUpload(&src, &region);
   src.transfer_buffer = (void *)colors;
   region.texture = pal;
   region.w = 256;
   region.h = 1;
   esUpload(&src, &region);
   SDL_GPUSampler *s = esSampler(SDL_GPU_FILTER_NEAREST);
   SDL_GPUTextureSamplerBinding bindings[] = {{idx, s}, {pal, s}, {pal, s}};
   SDL_GPUColorTargetInfo target = {.texture = out};
   int params[4] = {0};
   esBegin(&target);
   esBind(palette);
   esUniform(1, params, sizeof(params));
   esSamplers(0, bindings, 3);
   glDrawArrays(GL_TRIANGLES, 0, 3);
   Uint8 result[16];
   region.texture = out;
   region.w = region.h = 2;
   src.transfer_buffer = (void *)result;
   esDownload(&region, &src);
   assert(glGetError() == GL_NO_ERROR);
   for (int i = 0; i < 4; i++)
      assert(!memcmp(result + i * 4, colors + indices[i] * 4, 4));
   puts("shader links and palette OK");
   SDL_GPUTexture *art = esTexture(2, 2, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
   SDL_GPUTexture *ui = esTexture(2, 2, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
   Uint8 pixels[16] = {0, 0, 255, 255}, overlay[16] = {255, 255, 255, 128};
   region.texture = art;
   src.transfer_buffer = (void *)pixels;
   esUpload(&src, &region);
   region.texture = ui;
   src.transfer_buffer = (void *)overlay;
   esUpload(&src, &region);
   SDL_GPUTextureSamplerBinding layers[] = {{idx, s}, {pal, s}, {pal, s},
                                            {art, s}, {art, s}, {ui, s}};
   int uniforms[512] = {0};
   uniforms[3] = 2;
   uniforms[7] = 1;
   esBegin(&target);
   esBind(hd);
   esUniform(1, uniforms, sizeof(uniforms));
   esSamplers(0, layers, 6);
   glDrawArrays(GL_TRIANGLES, 0, 3);
   region.texture = out;
   src.transfer_buffer = (void *)result;
   esDownload(&region, &src);
   assert(glGetError() == GL_NO_ERROR);
   assert(result[0] == 128 && result[1] == 128 && result[2] == 255 && result[3] == 255);
   for (int i = 1; i < 4; i++)
      assert(!memcmp(result + 4 * i, colors, 4));
   assert(esAcquire(gpWindow, &out, NULL, NULL));
   assert(esSubmit());
   assert(glGetError() == GL_NO_ERROR);
   puts("HD, transparent fallback, UI blend and swap OK");
   esDestroy();
   SDL_DestroyWindow(gpWindow);
   SDL_Quit();
   return 0;
}
