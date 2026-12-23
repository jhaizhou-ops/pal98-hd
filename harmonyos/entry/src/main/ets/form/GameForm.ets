import { Want } from '@kit.AbilityKit';
import { formBindingData, FormExtensionAbility, formInfo } from '@kit.FormKit';
import { PreparedCard, prepareCard, readForms, updateForm, writeForms } from './CardData';

// 卡片添加时交出去的头像文件：系统读完之前不能关，等下次更新或移除时再关
const opened: Map<string, PreparedCard> = new Map();

export default class GameForm extends FormExtensionAbility {
  // 引擎用的是应用级 files/，不是模块级的
  private filesDir(): string {
    return this.context.getApplicationContext().filesDir;
  }

  private release(id: string): void {
    opened.get(id)?.close();
    opened.delete(id);
  }

  onAddForm(want: Want): formBindingData.FormBindingData {
    const p = want.parameters;
    const id = p ? p[formInfo.FormParam.IDENTITY_KEY] as string : '';
    const wide = p !== undefined && p[formInfo.FormParam.DIMENSION_KEY] === formInfo.FormDimension.Dimension_2_4;
    const card = prepareCard(this.filesDir(), wide);
    if (id) {
      const forms = readForms(this.filesDir());
      forms.set(id, wide);
      writeForms(this.filesDir(), forms);
      this.release(id);
      opened.set(id, card);
    }
    return formBindingData.createFormBindingData(card.content);
  }

  onUpdateForm(formId: string): void {
    updateForm(this.filesDir(), formId, readForms(this.filesDir()).get(formId) ?? false).then(() => this.release(formId));
  }

  onRemoveForm(formId: string): void {
    this.release(formId);
    const forms = readForms(this.filesDir());
    forms.delete(formId);
    writeForms(this.filesDir(), forms);
  }

  onAcquireFormState(want: Want): formInfo.FormState {
    return formInfo.FormState.READY;
  }
}
