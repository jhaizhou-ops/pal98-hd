// 鸿蒙游戏外壳共用的「避让区」读取：状态栏 / 挖孔 / 导航条 / 圆角 / 电脑右上角三键。
// 说明和用法见同目录《鸿蒙多设备UI适配规范.md》第 3、4 章。
// 约定：所有数值都是窗口内的 px（左上角为原点）；要 vp 就除以 density。
import { display, window } from '@kit.ArkUI';
import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { hilog } from '@kit.PerformanceAnalysisKit';

const DOMAIN = 0x0000;
const TAG = 'SafeArea';

/** 避让类型：状态栏（悬浮窗里是顶部控制条）、挖孔、底部导航条。 */
const TYPES: window.AvoidAreaType[] = [
  window.AvoidAreaType.TYPE_SYSTEM,
  window.AvoidAreaType.TYPE_CUTOUT,
  window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR,
];

export class SafeAreaInfo {
  /** 窗口大小，px。 */
  width: number = 0;
  height: number = 0;
  /** 1 vp 等于多少 px。用户改「显示大小」、换屏幕都会变，不要写死。 */
  density: number = 1;
  /** 四边要让出的距离，px。只给「贴边的按钮和文字」用，画面本身照旧铺满。 */
  left: number = 0;
  top: number = 0;
  right: number = 0;
  bottom: number = 0;
  /** 挖孔矩形，px。只想局部躲开挖孔、不想整条边留白时用它。 */
  cutouts: window.Rect[] = [];
  /** 屏幕圆角半径，px；系统没给就是 0。 */
  cornerRadius: number = 0;
  /** 电脑 / 自由窗口右上角三键占的宽和高，px；没有就是 0。 */
  titleButtonsWidth: number = 0;
  titleButtonsHeight: number = 0;
  /** 短边不到 600vp 用手机版界面，否则用平板版。看窗口，不看机型。 */
  phoneHud: boolean = true;
}

export class SafeArea {
  private win: window.Window;
  private onChange: (info: SafeAreaInfo) => void;
  private areas: Map<window.AvoidAreaType, window.AvoidArea> = new Map();

  // 回调里带的数据才是最新的；在 windowSizeChange 里重新 get 可能拿到旧值（官方 FAQ）。
  private avoidChanged: (options: window.AvoidAreaOptions) => void = (options: window.AvoidAreaOptions): void => {
    if (TYPES.indexOf(options.type) >= 0) {
      this.areas.set(options.type, options.area);
      this.publish();
    }
  };
  private sizeChanged: (size: window.Size) => void = (_size: window.Size): void => this.publish();

  constructor(win: window.Window, onChange: (info: SafeAreaInfo) => void) {
    this.win = win;
    this.onChange = onChange;
  }

  /** loadContent 完成后调用；会马上回调一次。 */
  start(): void {
    for (const type of TYPES) {
      try {
        this.areas.set(type, this.win.getWindowAvoidArea(type));
      } catch (error) {
        this.warn('get avoid area', error as BusinessError);
      }
    }
    try {
      this.win.on('avoidAreaChange', this.avoidChanged);
      this.win.on('windowSizeChange', this.sizeChanged);
    } catch (error) {
      this.warn('listen', error as BusinessError);
    }
    this.publish();
  }

  stop(): void {
    try {
      this.win.off('avoidAreaChange', this.avoidChanged);
      this.win.off('windowSizeChange', this.sizeChanged);
    } catch (error) {
      this.warn('unlisten', error as BusinessError);
    }
  }

  /** 每次都从零重算，不要和上一次取最大值：转屏后挖孔会换边。 */
  private publish(): void {
    const info = new SafeAreaInfo();
    try {
      const properties = this.win.getWindowProperties();
      info.width = properties.windowRect.width;
      info.height = properties.windowRect.height;
      const screen = properties.displayId === undefined ? display.getDefaultDisplaySync() :
        display.getDisplayByIdSync(properties.displayId);
      info.density = screen.densityPixels;
      info.cornerRadius = this.cornerRadius(screen);
    } catch (error) {
      this.warn('window size', error as BusinessError);
      return;
    }
    this.areas.forEach((area: window.AvoidArea, type: window.AvoidAreaType) => {
      // 要算上矩形离窗口边的距离，不能只取宽或高：Pura X 的挖孔离顶边还有 24px。
      if (area.leftRect.width > 0) {
        info.left = Math.max(info.left, area.leftRect.left + area.leftRect.width);
      }
      if (area.topRect.height > 0) {
        info.top = Math.max(info.top, area.topRect.top + area.topRect.height);
      }
      if (area.rightRect.width > 0) {
        info.right = Math.max(info.right, info.width - area.rightRect.left);
      }
      if (area.bottomRect.height > 0) {
        info.bottom = Math.max(info.bottom, info.height - area.bottomRect.top);
      }
      if (type === window.AvoidAreaType.TYPE_CUTOUT) {
        for (const rect of [area.leftRect, area.topRect, area.rightRect, area.bottomRect]) {
          if (rect.width > 0 && rect.height > 0) {
            info.cutouts.push(rect);
          }
        }
      }
    });
    try {
      const buttons = this.win.getTitleButtonRect(); // 单位是 vp
      info.titleButtonsWidth = (buttons.right + buttons.width) * info.density;
      info.titleButtonsHeight = (buttons.top + buttons.height) * info.density;
    } catch (error) {
      // 手机没有三键
    }
    info.phoneHud = Math.min(info.width, info.height) / info.density < 600;
    this.onChange(info);
  }

  private cornerRadius(screen: display.Display): number {
    if (deviceInfo.sdkApiVersion < 23) { // getRoundedCorner 从 API 23 开始有
      return 0;
    }
    try {
      let radius = 0;
      for (const corner of screen.getRoundedCorner()) {
        radius = Math.max(radius, corner.radius);
      }
      return radius;
    } catch (error) {
      return 0;
    }
  }

  private warn(step: string, error: BusinessError): void {
    hilog.warn(DOMAIN, TAG, '%{public}s failed: %{public}d %{public}s', step, error.code, error.message);
  }
}

/** 手机 / 平板进入全屏：铺满整窗，藏起状态栏和导航条。电脑上请用 maximize。 */
export async function enterGameFullScreen(win: window.Window): Promise<void> {
  if (deviceInfo.deviceType === '2in1') {
    await win.maximize(window.MaximizePresentation.ENTER_IMMERSIVE);
    return;
  }
  await win.setWindowLayoutFullScreen(true);
  await win.setSpecificSystemBarEnabled('status', false);
  await win.setSpecificSystemBarEnabled('navigationIndicator', false);
}
