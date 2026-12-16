# Linux 掌机版（PortMaster）

程序和资源分开发放。程序包不含游戏数据、高清素材、存档或预编译的第三方库源码。

## 安装

1. 把程序包解压到固件的 `ports/`，保留中文脚本名和目录结构。
2. 将自己有权使用的一份原始 `.pal98pak` 放进 `pal98hd_linux/data/`。保留文件，不要重新打 ZIP。
3. 启动「仙剑98重置版」。程序每次启动查询显示模式，默认使用 SDL3 和 OpenGL ES 3.0 全屏运行。保留场景光源，关闭景深模糊和泛光以减少采样开销。

```text
ports/
├── 仙剑98重置版.sh
└── pal98hd_linux/
    ├── sdlpal-direct
    ├── lib/
    └── data/
        ├── 仙剑98高清资源包.pal98pak
        └── direct-save/    # 首次启动创建，升级时保留
```

原包须为未加密的 ZIP Store，包含 `pal98pak.json`、`game/` 和 `hd2d_pack/`。程序在内存中建立只读索引，按需读取资源，不挂载文件系统，不解包，也不写入逐帧 JPEG。视频使用 FFmpeg 库顺序解码，原游戏仍控制帧号、声音和跳过操作。播放时请勿移动原包。

原包模式的存档、配置和游戏日志在 `data/direct-save/`。如已有完整的散文件目录（包括 `data/game/sss.mkf` 等必需的 MKF 文件、`sdlpal.cfg` 和 `hd2d/glyphs.tsv`），脚本优先在该目录启动，保留其原有存档和配置。两种模式之间不自动迁移存档。启动失败请先看 `pal98hd_linux/直读.log`。

## 可选的启动参数

同一份 `sdlpal-direct` 支持以下环境变量。无需单独安装设置界面。

| 变量 | 默认值 | 作用 |
|---|---|---|
| `PAL_RENDERER` | `gles` | 设为 `vulkan` 时使用 SDL GPU，需固件支持 Vulkan |
| `PAL_SWAP_AB` / `PAL_SWAP_XY` | `0` | 分别设为 `1` 交换游戏内手柄原始按钮 0/1、2/3，实际标签取决于手柄 |
| `SDLPAL_HD_QUALITY` | `fast` | `full` 保留原有景深和泛光，独立于游戏特效强度 |
| `PAL_PORT_DIR` | 脚本旁的 `pal98hd_linux` | 供外部启动器指定含程序、lib 和 data 的绝对目录 |

手动检测 Vulkan 可在程序目录运行
`LD_LIBRARY_PATH="$PWD/lib" PAL_RENDERER=vulkan ./sdlpal-direct --probe-renderer`。
检测成功返回 0 并输出 `PAL_RENDERER=vulkan`。普通启动时若 Vulkan 设备或交换链初始化失败，退出码 78 表示启动器可改用 GLES 重试。请勿在其他错误或游戏结束后自动重启。

## 构建与验证

目标环境为 Linux、glibc、Bash、flock 和 GLES 3.0。构建机需要 GNU Make、GCC/G++、GNU binutils（ld、readelf、strip）、pkg-config、Python 3。目标开发库包括 SDL3、GLESv2、libavif、libwebp、minizip、zlib 及 FFmpeg 的 libavformat、libavcodec、libavutil、libswscale（MOV 解复用、HEVC 解码）。无需 ffmpeg 可执行文件或 FUSE。

```sh
# 在仓库根目录运行。交叉编译时把 pkg-config 和头文件路径指向目标平台。
CROSS_COMPILE=aarch64-linux-gnu- unix/portmaster/build.sh /path/to/runtime

# 在能运行目标程序的环境中测试
bash unix/portmaster/test_launcher.sh
make -C unix GLES=1 DIRECT_PAK=1 USE_ALSA=0 check-pak
make -C unix GLES=1 USE_ALSA=0 check-gles
```

构建脚本使用 `GLES=1 DIRECT_PAK=1`，在当前目录生成 `仙剑98重置版.zip`。运行库目录需有 `libSDL3.so.0`、`art/*.so*`（所有需随包提供的目标动态库及其依赖）、`LICENSE-SDL.txt` 和 `licenses/`。打包脚本仅剥离发行副本的符号，并检查 SDL3、主要编解码库及 minizip 的动态依赖文件名。发行者仍要核对目标系统库、第三方许可及相应源码要求。可用 `ART_LIBS`、`PAK_LIBS`、`MOVIE_LIBS` 指定链接参数。FFmpeg 源码树含通用的 config.h，交叉编译时建议使用已安装的头文件或用 `-idirafter`，避免遮住 Opus 的配置。

仅直读构建使用 GNU ld 的 `--wrap`，将引擎的 `./pak/` 访问转到包内。动态库内部的文件操作不经过链接包装，因此给 FFmpeg 传入自定义 AVIO 流。新增资源读取方式时需检查 `unix/gles/pak.c` 的接口覆盖范围。详见 [GLES 适配和离屏测试](../gles/README.md)。
