/* -*- mode: c; tab-width: 4; c-basic-offset: 4; c-file-style: "linux" -*- */
//
// Copyright (c) 2011-2026, SDLPAL development team.
// All rights reserved.
//
// This file is part of SDLPAL.
//
// SDLPAL is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License version 3
// as published by the Free Software Foundation.
//
// harmonyos/native/ohos_util.c: HarmonyOS platform utilities (paths, log, WebP, device type).
//
// 沙盒 files/ 下：game/（原版游戏文件）、hd2d/（转换好的美术包）、save/（配置、存档、日志）。
// 资源包的导入和首次转换在 ArkTS 页面 + libpalinstall.so 里做完，引擎启动时这里只认结果。
// 测试：files/save/env.txt 里每行 KEY=VALUE 设成环境变量（引擎的自动测试开关 SDLPAL_AUTO_* 等，同安卓 --es env）。
//

#include "main.h"
#include "palcfg.h"
#include "util.h"

#include <deviceinfo.h>
#include <hilog/log.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <webp/decode.h>
#include <sensors/vibrator.h>

// 高清美术包的 PNG / JPEG：stb_image（别的平台跟着 GL 路径 video_glsl.c 编进来，鸿蒙只走 SDL_GPU）
#define SDL_STBIMAGE_IMPLEMENTATION
#include "SDL_stbimage.h"

#undef LOG_DOMAIN
#undef LOG_TAG
#define LOG_DOMAIN 0x0098
#define LOG_TAG    "pal98"

static char  g_szFiles[PAL_MAX_PATH];
static char  g_szGame[PAL_MAX_PATH];
static char  g_szSave[PAL_MAX_PATH];
static char  g_szArt[PAL_MAX_PATH];
static BOOL  g_fPC = FALSE;          // 2in1（鸿蒙 PC）
static BOOL  g_fTouched = FALSE;     // PC 上摸过触摸屏
static BOOL  g_fPhone = FALSE;       // 手机才有震动
static BOOL  g_fHaptic = TRUE;

LPCSTR UTIL_BasePath(VOID) { return g_szGame; }
LPCSTR UTIL_SavePath(VOID) { return g_szSave; }
const char *UTIL_HDArtPath(void) { return g_szArt; }

BOOL UTIL_OHOSTouchUI(VOID) { return !g_fPC || g_fTouched; }
VOID UTIL_OHOSNoteTouch(VOID) { g_fTouched = TRUE; }

VOID
UTIL_RequestPackReimport(
   VOID
)
{
   char path[PAL_MAX_PATH];
   int  fd;
   SDL_snprintf(path, sizeof(path), "%s/.reimport_ask", g_szFiles);
   fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
   if (fd >= 0) close(fd);
}

static BOOL
OHOS_FileExists(
   const char *path
)
{
   struct stat st;
   return stat(path, &st) == 0;
}

static VOID
OHOS_CopyFile(
   const char *src,
   const char *dst
)
{
   FILE *in = fopen(src, "rb"), *out;
   char buf[4096];
   size_t n;
   if (in == NULL) return;
   out = fopen(dst, "wb");
   if (out != NULL)
   {
      while ((n = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, n, out);
      fclose(out);
   }
   fclose(in);
}

static int
OHOS_NewestSave(
   VOID
)
/*++
  最近存的是第几格（1-5），没有存档返回 0。
--*/
{
   char        path[PAL_MAX_PATH];
   struct stat st;
   long long   best = 0;
   int         i, slot = 0;
   for (i = 1; i <= 5; i++)
   {
      long long t;
      SDL_snprintf(path, sizeof(path), "%s%d.rpg", g_szSave, i);
      if (stat(path, &st) != 0 || st.st_size <= 0) continue;
      t = (long long)st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000;
      if (slot == 0 || t > best) { best = t; slot = i; }
   }
   return slot;
}

static VOID
OHOS_LoadEnvFile(
   const char *path
)
{
   FILE *fp = fopen(path, "r");
   char line[1024];
   if (fp == NULL) return;
   while (fgets(line, sizeof(line), fp) != NULL)
   {
      char *eq, *end = line + strlen(line);
      while (end > line && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ')) *--end = '\0';
      if (line[0] == '#' || (eq = strchr(line, '=')) == NULL || eq == line) continue;
      *eq = '\0';
      setenv(line, eq + 1, 1);
      SDL_SetEnvironmentVariable(SDL_GetEnvironment(), line, eq + 1, true);      // SDL_getenv 看的是它自己的一份
      OH_LOG_Print(LOG_APP, LOG_INFO, LOG_DOMAIN, LOG_TAG, "env %{public}s=%{public}s", line, eq + 1);
   }
   fclose(fp);
}

int
UTIL_Platform_Startup(
   int   argc,
   char *argv[]
)
{
   const char *files = SDL_GetOpenHarmonyInternalStoragePath();
   const char *dev = OH_GetDeviceType();
   char cfg[PAL_MAX_PATH], def[PAL_MAX_PATH], mark[PAL_MAX_PATH];

   SDL_strlcpy(g_szFiles, files ? files : "/data/storage/el2/base/files", sizeof(g_szFiles));
   SDL_snprintf(g_szGame, sizeof(g_szGame), "%s/game/", g_szFiles);
   SDL_snprintf(g_szSave, sizeof(g_szSave), "%s/save/", g_szFiles);
   mkdir(g_szSave, 0755);

   //
   // 美术包：转换完成（.installed）才用；没转完就先用原版画面
   //
   SDL_snprintf(mark, sizeof(mark), "%s/hd2d/.installed", g_szFiles);
   if (OHOS_FileExists(mark))
      SDL_snprintf(g_szArt, sizeof(g_szArt), "%s/hd2d", g_szFiles);
   else
      g_szArt[0] = '\0';

   //
   // 没有配置就放资源包带的默认配置（中文文本、音乐、GPU 等，在 game/sdlpal.cfg.default）
   //
   SDL_snprintf(cfg, sizeof(cfg), "%ssdlpal.cfg", g_szSave);
   SDL_snprintf(def, sizeof(def), "%ssdlpal.cfg.default", g_szGame);
   if (!OHOS_FileExists(cfg) && OHOS_FileExists(def)) OHOS_CopyFile(def, cfg);

   g_fPC = (dev != NULL && SDL_strcmp(dev, "2in1") == 0);
   g_fPhone = (dev != NULL && SDL_strcmp(dev, "phone") == 0);
   SDL_snprintf(mark, sizeof(mark), "%sno_haptic", g_szSave);
   g_fHaptic = !OHOS_FileExists(mark);

   //
   // 系统按「游戏」处理声音（不设的话按「影片」）
   //
   SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");

   //
   // 从图标菜单或桌面卡片点「继续游戏」进来的：跳过片头和主菜单，直接读最近的存档
   //
   SDL_snprintf(mark, sizeof(mark), "%s/.continue", g_szFiles);
   if (OHOS_FileExists(mark))
   {
      int slot = OHOS_NewestSave();
      unlink(mark);
      if (slot > 0)
      {
         char n[8];
         SDL_snprintf(n, sizeof(n), "%d", slot);
         SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "SDLPAL_AUTO_SLOT", n, true);      // SDL_getenv 看的是它自己的一份，setenv 改不到
      }
   }

   SDL_snprintf(mark, sizeof(mark), "%senv.txt", g_szSave);
   OHOS_LoadEnvFile(mark);

   OH_LOG_Print(LOG_APP, LOG_INFO, LOG_DOMAIN, LOG_TAG, "startup: device %{public}s, game %{public}s, art %{public}s",
      dev ? dev : "?", g_szGame, g_szArt[0] ? g_szArt : "(none)");
   return 0;
}

static void
OHOS_Log(
   LOGLEVEL    level,
   const char *str,
   const char *_
)
{
   static const LogLevel map[] = { LOG_DEBUG, LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR, LOG_FATAL };
   OH_LOG_Print(LOG_APP, map[level < 0 ? 0 : (level > 5 ? 5 : level)], LOG_DOMAIN, LOG_TAG, "%{public}s", str);
}

INT
UTIL_Platform_Init(
   int   argc,
   char *argv[]
)
{
   UTIL_LogAddOutputCallback(OHOS_Log, PAL_DEFAULT_LOGLEVEL);
   //
   // 资源包带的默认配置是 LogLevel=1（调试）：每执行一条脚本就在游戏线程里开关一次日志文件，越玩越大。
   // 平时只记警告以上；要看脚本日志，在 save/env.txt 里写 SDLPAL_LOG_DEBUG=1
   //
   if (SDL_getenv("SDLPAL_LOG_DEBUG") == NULL && gConfig.iLogLevel < LOGLEVEL_WARNING) gConfig.iLogLevel = LOGLEVEL_WARNING;
   gConfig.fLaunchSetting = FALSE;
   gConfig.fUseTouchOverlay = TRUE;       // 菜单钮总是生成；PC 上没摸过触摸屏时不画（UTIL_OHOSTouchUI）
   return 0;
}

VOID
UTIL_Platform_Quit(
   VOID
)
{
}

BOOL
UTIL_GetScreenSize(
   DWORD *pdwScreenWidth,
   DWORD *pdwScreenHeight
)
{
   return FALSE;
}

BOOL
UTIL_IsAbsolutePath(
   LPCSTR lpszFileName
)
{
   return lpszFileName != NULL && lpszFileName[0] == '/';
}

SDL_Surface *
UTIL_PlatformLoadImage(
   const char *path
)
/*++
  美术包里的 WebP（精灵、法线深度）：libwebp 解成 RGBA32（不预乘）。失败返回 NULL。
--*/
{
   int fd = open(path, O_RDONLY | O_CLOEXEC);
   struct stat st;
   uint8_t *data;
   int w = 0, h = 0;
   SDL_Surface *s = NULL;

   if (fd < 0) return NULL;
   if (fstat(fd, &st) != 0 || st.st_size <= 0 || st.st_size > (64 << 20))
   {
      close(fd);
      return NULL;
   }
   data = (uint8_t *)malloc((size_t)st.st_size);
   if (data != NULL && read(fd, data, (size_t)st.st_size) == st.st_size &&
       WebPGetInfo(data, (size_t)st.st_size, &w, &h) && w > 0 && h > 0)
   {
      s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
      if (s != NULL && WebPDecodeRGBAInto(data, (size_t)st.st_size, (uint8_t *)s->pixels,
                                          (size_t)s->pitch * h, s->pitch) == NULL)
      {
         SDL_DestroySurface(s);
         s = NULL;
      }
   }
   free(data);
   close(fd);
   return s;
}

BOOL
UTIL_WriteFileAtomic(
   const char *pszName,
   const void *lpData,
   size_t      cb
)
{
   char        path[PAL_MAX_PATH], tmp[PAL_MAX_PATH];
   const char *p = (const char *)lpData;
   size_t      left = cb;
   int         fd;

   SDL_snprintf(path, sizeof(path), "%s%s", g_szSave, pszName);
   SDL_snprintf(tmp, sizeof(tmp), "%s.tmp", path);
   fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
   if (fd < 0) return FALSE;
   while (left > 0)
   {
      ssize_t n = write(fd, p, left);
      if (n <= 0) break;
      p += n;
      left -= (size_t)n;
   }
   if (left == 0 && fsync(fd) != 0) left = 1;
   if (close(fd) != 0) left = 1;
   if (left == 0 && rename(tmp, path) == 0) return TRUE;
   unlink(tmp);
   OH_LOG_Print(LOG_APP, LOG_ERROR, LOG_DOMAIN, LOG_TAG, "write %{public}s failed", pszName);
   return FALSE;
}

static size_t
OHOS_JsonString(
   char       *out,
   size_t      cb,
   LPCWSTR     s
)
/*++
  词条（宽字符）→ 带引号的 UTF-8 JSON 字符串。
--*/
{
   size_t n = 0;
   if (cb < 3) return 0;
   out[n++] = '"';
   for (; s != NULL && *s && n + 6 < cb; s++)
   {
      unsigned c = (unsigned)*s;
      if (c < 0x20 || c == '"' || c == '\\') continue;
      if (c < 0x80) out[n++] = (char)c;
      else if (c < 0x800) { out[n++] = (char)(0xC0 | (c >> 6)); out[n++] = (char)(0x80 | (c & 0x3F)); }
      else { out[n++] = (char)(0xE0 | (c >> 12)); out[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[n++] = (char)(0x80 | (c & 0x3F)); }
   }
   out[n++] = '"';
   out[n] = '\0';
   return n;
}

VOID
UTIL_GameSaved(
   int         iSaveSlot
)
{
   char   json[2048], name[64], face[PAL_MAX_PATH] = "", file[32];
   int    i, n;
   BYTE  *buf;

   if (iSaveSlot < 1 || iSaveSlot > 5) return;

   buf = (BYTE *)malloc(PAL_RLEBUFSIZE);
   if (buf != NULL)
   {
      WORD w = gpGlobals->g.PlayerRoles.rgwAvatar[gpGlobals->rgParty[0].wPlayerRole];
      if (PAL_MKFReadChunk(buf, PAL_RLEBUFSIZE, w, gpGlobals->f.fpRGM) <= 0 || !VIDEO_HDUI_FacePath(buf, face, sizeof(face))) face[0] = '\0';
      free(buf);
   }

   n = SDL_snprintf(json, sizeof(json), "{\"cash\":%u,\"face\":\"%s\",\"party\":[", (unsigned)gpGlobals->dwCash, face);
   for (i = 0; i <= gpGlobals->wMaxPartyMemberIndex && i < MAX_PLAYERS_IN_PARTY; i++)
   {
      WORD r = gpGlobals->rgParty[i].wPlayerRole;
      const PLAYERROLES *p = &gpGlobals->g.PlayerRoles;
      OHOS_JsonString(name, sizeof(name), PAL_GetWord(p->rgwName[r]));
      n += SDL_snprintf(json + n, sizeof(json) - n, "%s{\"name\":%s,\"level\":%d,\"hp\":%d,\"maxHp\":%d,\"mp\":%d,\"maxMp\":%d}",
         i ? "," : "", name, p->rgwLevel[r], p->rgwHP[r], p->rgwMaxHP[r], p->rgwMP[r], p->rgwMaxMP[r]);
      if (n >= (int)sizeof(json) - 4) return;
   }
   SDL_strlcat(json, "]}", sizeof(json));
   SDL_snprintf(file, sizeof(file), "card_%d.json", iSaveSlot);
   UTIL_WriteFileAtomic(file, json, SDL_strlen(json));
}

BOOL UTIL_HasHaptic(VOID) { return g_fPhone; }
BOOL UTIL_HapticOn(VOID) { return g_fHaptic; }

VOID
UTIL_SetHaptic(
   BOOL        fOn
)
{
   char path[PAL_MAX_PATH];
   g_fHaptic = fOn;
   SDL_snprintf(path, sizeof(path), "%sno_haptic", g_szSave);
   if (fOn) unlink(path);
   else
   {
      int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
      if (fd >= 0) close(fd);
   }
   if (fOn) UTIL_Haptic(2);      // 打开时震一下，让玩家知道是什么感觉
}

VOID
UTIL_Haptic(
   int         iLevel
)
/*++
  80 毫秒内不重复震（群攻一次打中好几个只震一下），除非这次更重。
--*/
{
   static const int rgDuration[4] = { 0, 12, 22, 40 };      // 毫秒
   static Uint64    qwLast = 0;
   static int       iLast = 0;
   static BOOL      fLogged = FALSE;
   Vibrator_Attribute attr = { .vibratorId = 0, .usage = VIBRATOR_USAGE_PHYSICAL_FEEDBACK };
   Uint64           now = SDL_GetTicks();
   int32_t          rc;

   if (!g_fPhone || !g_fHaptic || g_bAppInBackground || iLevel < 1 || iLevel > 3) return;
   if (now - qwLast < 80 && iLevel <= iLast) return;
   qwLast = now;
   iLast = iLevel;
   rc = OH_Vibrator_PlayVibration(rgDuration[iLevel], attr);
   if (rc != 0 && !fLogged)
   {
      fLogged = TRUE;
      OH_LOG_Print(LOG_APP, LOG_WARN, LOG_DOMAIN, LOG_TAG, "vibrator: %{public}d", rc);
   }
}
