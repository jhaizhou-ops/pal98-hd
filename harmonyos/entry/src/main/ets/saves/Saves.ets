// 存档目录 files/save/：查有哪些存档，导出成一个 zip，从 zip 或单个 .rpg 导入。
//   - 只动 1.rpg … 5.rpg 和它们的摘要 card_<n>.json（引擎写的，桌面卡片用），配置不导出。
//   - 导入前把现有的五格存档整份备份到 files/save_backup/<时间>/（留最近五份）；中途失败就按备份还原。
import { fileIo as fs } from '@kit.CoreFileKit';
import { zlib } from '@kit.BasicServicesKit';

const SLOTS: number[] = [1, 2, 3, 4, 5];
const SLOT_NAMES: string[] = ['', '进度一', '进度二', '进度三', '进度四', '进度五'];
const MIN_SIZE: number = 10 * 1024;
const MAX_SIZE: number = 1024 * 1024;
const KEEP_BACKUPS: number = 5;

export class SaveSlot {
  slot: number = 0;
  path: string = '';
  time: number = 0;       // 毫秒
}

export function slotName(slot: number): string {
  return SLOT_NAMES[slot] ?? '';
}

export function saveDir(filesDir: string): string {
  return `${filesDir}/save`;
}

function exists(path: string): boolean {
  try {
    return fs.accessSync(path);
  } catch (e) {
    return false;
  }
}

function removeTree(path: string): void {
  if (!exists(path)) {
    return;
  }
  if (fs.statSync(path).isDirectory()) {
    fs.rmdirSync(path);
  } else {
    fs.unlinkSync(path);
  }
}

function freshDir(path: string): string {
  removeTree(path);
  fs.mkdirSync(path, true);
  return path;
}

export function stamp(): string {
  const d = new Date();
  const two = (n: number): string => String(n).padStart(2, '0');
  return `${d.getFullYear()}${two(d.getMonth() + 1)}${two(d.getDate())}-${two(d.getHours())}${two(d.getMinutes())}${two(d.getSeconds())}`;
}

/** 现有存档，最近存的排最前。 */
export function listSaves(dir: string): SaveSlot[] {
  const out: SaveSlot[] = [];
  for (const n of SLOTS) {
    const path = `${dir}/${n}.rpg`;
    try {
      const st = fs.statSync(path);
      if (st.size > 0) {
        const s = new SaveSlot();
        s.slot = n;
        s.path = path;
        s.time = st.mtime * 1000;
        out.push(s);
      }
    } catch (e) {
      // 这一格没有存档
    }
  }
  return out.sort((a: SaveSlot, b: SaveSlot) => b.time - a.time);
}

/** 打包到 cacheDir，返回 zip 的路径；没有存档返回空串。 */
export async function packSaves(filesDir: string, cacheDir: string): Promise<string> {
  const saves = listSaves(saveDir(filesDir));
  if (saves.length === 0) {
    return '';
  }
  const work = freshDir(`${cacheDir}/save_export`);
  const folder = `${work}/pal98save`;
  fs.mkdirSync(folder, true);
  for (const s of saves) {
    fs.copyFileSync(s.path, `${folder}/${s.slot}.rpg`);
    const card = `${saveDir(filesDir)}/card_${s.slot}.json`;
    if (exists(card)) {
      fs.copyFileSync(card, `${folder}/card_${s.slot}.json`);
    }
  }
  const zip = `${work}/${exportName()}`;
  await zlib.compressFile(folder, zip, {});
  return zip;
}

export function exportName(): string {
  return `仙剑98存档-${stamp()}.zip`;
}

export function copyToUri(path: string, uri: string): void {
  const src = fs.openSync(path, fs.OpenMode.READ_ONLY);
  try {
    const dst = fs.openSync(uri, fs.OpenMode.READ_WRITE | fs.OpenMode.TRUNC);
    try {
      fs.copyFileSync(src.fd, dst.fd);
      fs.fsyncSync(dst.fd);
    } finally {
      fs.closeSync(dst);
    }
  } finally {
    fs.closeSync(src);
  }
}

function findSaves(dir: string, depth: number): SaveSlot[] {
  const here = listSaves(dir).filter((s: SaveSlot) => {
    const size = fs.statSync(s.path).size;
    return size >= MIN_SIZE && size <= MAX_SIZE;
  });
  if (here.length > 0 || depth <= 0) {
    return here;
  }
  for (const name of fs.listFileSync(dir)) {
    const sub = `${dir}/${name}`;
    if (fs.statSync(sub).isDirectory()) {
      const found = findSaves(sub, depth - 1);
      if (found.length > 0) {
        return found;
      }
    }
  }
  return [];
}

/** 把玩家选的文件拷进来解开，返回里面的存档；不是存档返回空表。这一步不动现有存档。 */
export async function readImport(uri: string, cacheDir: string): Promise<SaveSlot[]> {
  const work = freshDir(`${cacheDir}/save_import`);
  const name = decodeURIComponent(uri.substring(uri.lastIndexOf('/') + 1));
  const single = name.match(/^([1-5])\.rpg$/i);
  const folder = `${work}/files`;
  fs.mkdirSync(folder, true);
  const local = single ? `${folder}/${single[1]}.rpg` : `${work}/in.zip`;
  const src = fs.openSync(uri, fs.OpenMode.READ_ONLY);
  try {
    if (fs.statSync(src.fd).size > 16 * MAX_SIZE) {
      return [];
    }
    fs.copyFileSync(src.fd, local);
  } finally {
    fs.closeSync(src);
  }
  if (!single) {
    try {
      await zlib.decompressFile(local, folder);
    } catch (e) {
      return [];
    }
  }
  return findSaves(folder, 3);
}

function restore(backup: string, dir: string): void {
  for (const n of SLOTS) {
    for (const name of [`${n}.rpg`, `card_${n}.json`]) {
      if (exists(`${backup}/${name}`)) {
        fs.copyFileSync(`${backup}/${name}`, `${dir}/${name}`);
      } else if (exists(`${dir}/${name}`)) {
        fs.unlinkSync(`${dir}/${name}`);
      }
    }
  }
}

/** 先整份备份，再换上导入的存档；失败还原并抛出错误。 */
export function applyImport(filesDir: string, incoming: SaveSlot[]): void {
  const dir = saveDir(filesDir);
  const root = `${filesDir}/save_backup`;
  const backup = `${root}/${stamp()}`;
  if (!exists(dir)) {
    fs.mkdirSync(dir, true);
  }
  fs.mkdirSync(backup, true);
  for (const n of SLOTS) {
    for (const name of [`${n}.rpg`, `card_${n}.json`]) {
      if (exists(`${dir}/${name}`)) {
        fs.copyFileSync(`${dir}/${name}`, `${backup}/${name}`);
      }
    }
  }
  try {
    // 最近的那份最后写，「继续游戏」按修改时间找它
    for (const s of incoming.slice().reverse()) {
      const card = `${dir}/card_${s.slot}.json`;
      const from = s.path.replace(`${s.slot}.rpg`, `card_${s.slot}.json`);
      if (exists(from)) {
        fs.copyFileSync(from, card);
      } else if (exists(card)) {
        fs.unlinkSync(card);
      }
      const tmp = `${dir}/${s.slot}.rpg.tmp`;
      fs.copyFileSync(s.path, tmp);
      fs.renameSync(tmp, `${dir}/${s.slot}.rpg`);
      fs.utimes(`${dir}/${s.slot}.rpg`, Date.now() - incoming.indexOf(s) * 1000);
    }
  } catch (e) {
    restore(backup, dir);
    throw e as Error;
  }
  const old = fs.listFileSync(root).sort();
  for (const name of old.slice(0, Math.max(0, old.length - KEEP_BACKUPS))) {
    removeTree(`${root}/${name}`);
  }
}
