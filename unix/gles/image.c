// The HD prefetch pool calls this concurrently. Keep decoder state per tile.
#include <SDL3/SDL.h>
#include <avif/avif.h>
#include <webp/decode.h>

SDL_Surface *PAL_DecodeImage(Uint8 *bytes, size_t size)
{
   SDL_Surface *out = NULL;
   if (!bytes)
      return NULL;

   int w, h;
   if (WebPGetInfo(bytes, size, &w, &h))
   {
      out = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
      if (out && !WebPDecodeRGBAInto(bytes, size, out->pixels, (size_t)h * out->pitch, out->pitch))
      {
         SDL_DestroySurface(out);
         out = NULL;
      }
   }
   else
   {
      avifDecoder *decoder = avifDecoderCreate();
      avifImage *image = avifImageCreateEmpty();
      if (decoder && image)
      {
         decoder->maxThreads = 1;
         if (avifDecoderReadMemory(decoder, image, bytes, size) == AVIF_RESULT_OK)
         {
            avifRGBImage rgb;
            avifRGBImageSetDefaults(&rgb, image);
            rgb.format = AVIF_RGB_FORMAT_RGBA;
            rgb.depth = 8;
            out = SDL_CreateSurface(image->width, image->height, SDL_PIXELFORMAT_RGBA32);
            if (out)
            {
               rgb.pixels = out->pixels;
               rgb.rowBytes = out->pitch;
               if (avifImageYUVToRGB(image, &rgb) != AVIF_RESULT_OK)
               {
                  SDL_DestroySurface(out);
                  out = NULL;
               }
            }
         }
      }
      if (image)
         avifImageDestroy(image);
      if (decoder)
         avifDecoderDestroy(decoder);
   }
   SDL_free(bytes);
   return out;
}

SDL_Surface *UTIL_PlatformLoadImage(const char *path)
{
   size_t size = 0;
   Uint8 *bytes = SDL_LoadFile(path, &size);
   return PAL_DecodeImage(bytes, size);
}
