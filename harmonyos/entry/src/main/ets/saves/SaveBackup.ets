// 系统的换机克隆、备份恢复：只带 files/save/（profile/backup_config.json），3.7 GB 的美术资源不带，换机后重新导入资源包。
import { BackupExtensionAbility, BundleVersion } from '@kit.CoreFileKit';
import { hilog } from '@kit.PerformanceAnalysisKit';

export default class SaveBackup extends BackupExtensionAbility {
  async onBackup(): Promise<void> {
    hilog.info(0x0098, 'pal98-backup', 'backup saves');
  }

  async onRestore(bundleVersion: BundleVersion): Promise<void> {
    hilog.info(0x0098, 'pal98-backup', 'restore saves from %{public}s', bundleVersion.name);
  }
}
