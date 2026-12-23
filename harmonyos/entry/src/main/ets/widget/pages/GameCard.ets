// 桌面卡片。2×2：领队头像、等级、存档时间；2×4：再加全队体力真气和金钱。整张点击 = 继续游戏（读最近的存档）。
class Member {
  name: string = '';
  level: number = 0;
  hp: number = 0;
  maxHp: number = 0;
  mp: number = 0;
  maxMp: number = 0;
}

const storage = new LocalStorage();

@Entry(storage)
@Component
struct GameCard {
  @LocalStorageProp('wide') wide: boolean = false;
  @LocalStorageProp('has') has: boolean = false;
  @LocalStorageProp('slot') slot: string = '';
  @LocalStorageProp('time') time: string = '';
  @LocalStorageProp('cash') cash: string = '';
  @LocalStorageProp('face') face: string = '';
  @LocalStorageProp('party') party: Member[] = [];

  @Builder
  Portrait() {
    if (this.face !== '') {
      Image(this.face)
        .width('100%')
        .height('100%')
        .objectFit(ImageFit.Contain)
        .align(Alignment.Bottom)
    }
  }

  @Builder
  Bar(value: number, max: number, color: string) {
    Stack({ alignContent: Alignment.Start }) {
      Row().width('100%').height(4).borderRadius(2).backgroundColor('#33FFFFFF')
      Row().width(`${max > 0 ? Math.min(100, value * 100 / max) : 0}%`).height(4).borderRadius(2).backgroundColor(color)
    }.width('100%')
  }

  @Builder
  Empty() {
    Column({ space: 6 }) {
      Text('仙剑奇侠传').fontSize(20).fontWeight(FontWeight.Bold).fontColor('#F3DFA8')
      Text('点开踏上仙途').fontSize(13).fontColor('#C9D3E6')
    }
    .width('100%').height('100%').justifyContent(FlexAlign.Center)
  }

  @Builder
  Small() {
    Stack({ alignContent: Alignment.Bottom }) {
      Column() { this.Portrait() }
        .width('100%').height('100%').padding({ top: 8, bottom: 34 })
      Column({ space: 2 }) {
        Text(this.party.length > 0 ? `${this.party[0].name}  ${this.party[0].level} 级` : this.slot)
          .fontSize(16).fontWeight(FontWeight.Bold).fontColor('#F3DFA8').maxLines(1)
        Text(this.time).fontSize(12).fontColor('#C9D3E6').maxLines(1)
      }
      .width('100%').padding({ top: 18, bottom: 10 })
      .linearGradient({ angle: 180, colors: [['#000A0F24', 0], ['#F00A0F24', 0.45]] })
    }.width('100%').height('100%')
  }

  @Builder
  Wide() {
    Row({ space: 10 }) {
      Column() { this.Portrait() }
        .width('34%').height('100%').padding({ top: 6 })
      Column({ space: 6 }) {
        Text('继续仙途').fontSize(18).fontWeight(FontWeight.Bold).fontColor('#F3DFA8')
        ForEach(this.party, (m: Member) => {
          Row({ space: 8 }) {
            Text(`${m.name} ${m.level} 级`).fontSize(12).fontColor('#F3EAD6').maxLines(1).width(86)
            Column({ space: 3 }) {
              this.Bar(m.hp, m.maxHp, '#D9574A')
              this.Bar(m.mp, m.maxMp, '#4A8FD9')
            }.layoutWeight(1)
          }.width('100%')
        }, (m: Member, i: number) => `${i}-${m.name}-${m.level}-${m.hp}-${m.mp}`)
        Text(this.cash !== '' ? `${this.time} · ${this.cash}` : `${this.slot} · ${this.time}`)
          .fontSize(12).fontColor('#C9D3E6').maxLines(1)
      }
      .layoutWeight(1).height('100%').justifyContent(FlexAlign.Center).alignItems(HorizontalAlign.Start)
      .padding({ right: 14 })
    }.width('100%').height('100%')
  }

  build() {
    Column() {
      if (!this.has) {
        this.Empty()
      } else if (this.wide) {
        this.Wide()
      } else {
        this.Small()
      }
    }
    .width('100%').height('100%')
    .linearGradient({ angle: 160, colors: [['#1B2650', 0], ['#0A0F24', 1]] })
    .onClick(() => {
      postCardAction(this, { action: 'router', abilityName: 'EntryAbility', params: { shortcut: 'continue' } });
    })
  }
}
