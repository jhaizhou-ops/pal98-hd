# Linux OpenGL ES 3.0

For SDL3 systems with GLES 3.0 but no usable Vulkan driver, build a separate
executable with Python 3, SDL3 development files, libavif, libwebp and GLES3 headers / libGLESv2.

```sh
make -C unix GLES=1 USE_ALSA=0
make -C unix GLES=1 USE_ALSA=0 check-gles
```

Run unix/sdlpal-gles from the usual game directory with GPU rendering enabled
and the legacy GLSL filter disabled. The default unix/sdlpal build still uses
SDL GPU. The handheld executable also supports the SDL GPU Vulkan path with
`PAL_RENDERER=vulkan`. GLES is the default.

With GLES selected, the adapter executes only the operations used by video_gpu.c on the window
thread. It shares the engine's HD logic and settings. shaders.py translates
the current shader layout conventions, using the embedded SPIR-V array
addresses as lookup keys. When shader layouts change, update the generator
and run check-gles on a GLES display or with Mesa offscreen.

```sh
EGL_PLATFORM=surfaceless SDL_VIDEO_DRIVER=offscreen MESA_GLES_VERSION_OVERRIDE=3.0 make -C unix GLES=1 USE_ALSA=0 check-gles
```

The test uses synthetic pixels and checks shader linking, palette lookup,
HD composition, transparency, UI blending and presentation. It does not
measure hardware performance or exercise a complete game session.

See [Linux handheld packaging](../portmaster/README.md) for runtime dependencies and data paths.
