// 桌面卡片的数据：只读最近那格存档的摘要 save/card_<n>.json（引擎存档时写的），不解析存档本身。
// 头像用玩家自己导入的资源包里的图，安装包里不带。
import { fileIo as fs } from '@kit.CoreFileKit';
import { formBindingData, formProvider } from '@kit.FormKit';
import { listSaves, saveDir, SaveSlot, slotName } from '../saves/Saves';

export class CardMember {
  name: string = '';
  level: number = 0;
  hp: number = 0;
  maxHp: number = 0;
  mp: number = 0;
  maxMp: number = 0;
}

interface CardSummary {
  cash: number;
  face: string;
  party: CardMember[];
}

export class CardContent {
  wide: boolean = false;
  has: boolean = false;
  slot: string = '';
  time: string = '';
  cash: string = '';
  face: string = '';
  party: CardMember[] = [];
  formImages: Record<string, number> = {};
}

export class PreparedCard {
  content: CardContent = new CardContent();
  files: fs.File[] = [];

  close(): void {
    for (const f of this.files) {
      try {
        fs.closeSync(f);
      } catch (e) {
        // 已经关了
      }
    }
    this.files = [];
  }
}

function timeText(ms: number): string {
  const d = new Date(ms);
  return `${d.getMonth() + 1}月${d.getDate()}日 ${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`;
}

export function prepareCard(filesDir: string, wide: boolean): PreparedCard {
  const card = new PreparedCard();
  const c = card.content;
  c.wide = wide;
  const saves: SaveSlot[] = listSaves(saveDir(filesDir));
  if (saves.length === 0) {
    return card;
  }
  const last = saves[0];
  c.has = true;
  c.slot = slotName(last.slot);
  c.time = timeText(last.time);
  try {
    const s = JSON.parse(fs.readTextSync(`${saveDir(filesDir)}/card_${last.slot}.json`)) as CardSummary;
    c.cash = `${s.cash} 文`;
    c.party = s.party;
    // 从别的设备导入的摘要，路径可能对不上：只取文件名，到本机的美术包里找
    const name = s.face.substring(s.face.lastIndexOf('/') + 1);
    if (name !== '') {
      const f = fs.openSync(`${filesDir}/hd2d/ui/face/${name}`, fs.OpenMode.READ_ONLY);
      card.files.push(f);
      const key = `face_${name.replace('.', '_')}`;
      c.formImages[key] = f.fd;
      c.face = `memory://${key}`;
    }
  } catch (e) {
    // 旧版本存的档没有摘要，或者没装美术包：只显示第几格和时间
  }
  return card;
}

// 卡片 id → 是不是 2×4，一行一个「id 0/1」。尺寸只有添加卡片时才知道
function idsFile(filesDir: string): string {
  return `${filesDir}/form_ids.txt`;
}

export function readForms(filesDir: string): Map<string, boolean> {
  const out = new Map<string, boolean>();
  try {
    for (const line of fs.readTextSync(idsFile(filesDir)).split('\n')) {
      const p = line.split(' ');
      if (p.length === 2) {
        out.set(p[0], p[1] === '1');
      }
    }
  } catch (e) {
    // 还没有卡片
  }
  return out;
}

export function writeForms(filesDir: string, forms: Map<string, boolean>): void {
  const lines: string[] = [];
  forms.forEach((wide: boolean, id: string) => {
    lines.push(`${id} ${wide ? 1 : 0}`);
  });
  const f = fs.openSync(idsFile(filesDir), fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);
  try {
    fs.writeSync(f.fd, lines.join('\n'));
  } finally {
    fs.closeSync(f);
  }
}

export async function updateForm(filesDir: string, id: string, wide: boolean): Promise<void> {
  const card = prepareCard(filesDir, wide);
  try {
    await formProvider.updateForm(id, formBindingData.createFormBindingData(card.content));
  } catch (e) {
    // 卡片已经被移除
  } finally {
    card.close();
  }
}

/** 游戏切到后台、导入存档后调用。 */
export function refreshForms(filesDir: string): void {
  readForms(filesDir).forEach((wide: boolean, id: string) => {
    updateForm(filesDir, id, wide);
  });
}
