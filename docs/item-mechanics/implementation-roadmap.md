# Frontierの出現頻度と実装順

## ITM-PLAN-001

`TEST_CONFIRMED`。既存のExporter集計を対象のheadless ELFで再実行した。2,040セットのうち Request生成1,996、持ち物を正規化せず開始可能992、指定の技・特性を含む全条件／厳密モード108。計測は各セットを先発とし、対戦相手は持ち物なし・たいあたりのカビゴン、Single。対戦の頻度、複数形式の開始成功、今後の追加分はこの計測に含まれない。[GC V19 export tally](https://github.com/koziyagoukei/PokeEm-expansion-CanuseJP-GC/blob/2d1e107ad820a3b0a601af968b49856f74151ee1/test/battle/gc_consumable_export.c#L243) · [M4-B1b集計結果](https://github.com/koziyagoukei/gba-gc-extension/blob/44c51538c7e5efbeb27bee91d5cc8a0a89cab14b/docs/items.md#L795)

`SOURCE_CONFIRMED`（生の出現数）／`INFERRED`（上限）。下表の「品目だけ」は、全出現を効果対応にできた場合の上限。「品目＋特性の上限」は、テンプレートの特性が `ItemAbility` に列挙されるセットを除外。「厳密の上限」は、さらに `ResolveEffects` のswitchに入らないことを静的に検出できる技を1つ以上持つセットを除外。後二列は上限の絞り込みで、実際の増分は0からこの範囲にある。技フラグ、対応する追加効果、個体化後の特性、他の正規化条件、Request生成時の選別は別途効く。新しい品と一緒に技・特性まで対応した場合にはこの上限も変わる。複合ロスターの成功率には外挿しない。[ResolveEffects](https://github.com/koziyagoukei/PokeEm-expansion-CanuseJP-GC/blob/2d1e107ad820a3b0a601af968b49856f74151ee1/src/frontier_gc_battle.c#L639) · [ItemAbility](https://github.com/koziyagoukei/PokeEm-expansion-CanuseJP-GC/blob/2d1e107ad820a3b0a601af968b49856f74151ee1/src/frontier_gc_battle.c#L1700) · [CheckItems](https://github.com/koziyagoukei/PokeEm-expansion-CanuseJP-GC/blob/2d1e107ad820a3b0a601af968b49856f74151ee1/src/frontier_gc_battle.c#L1796)

| 品目 | 出現＝品目だけの上限 | 品目＋特性の上限 | 厳密の上限 | 主な残件・コストと優先順 |
|---|---:|---:|---:|---|
| いのちのたま | 142 | 141 | 56 | ふいうち・はたきおとす・はねやすめ、ねんちゃく。中、B1c初回 |
| こだわりスカーフ | 119 | 114 | 40 | トリック等、おみとおし・じんばいったい。大、B1d |
| とつげきチョッキ | 95 | 91 | 37 | はたきおとす・ふいうち、ねんちゃく等。中、B1dの選択制限 |
| あつぞこブーツ | 79 | 77 | 11 | はねやすめ・こうそくスピン、おみとおし等。大、設置技基盤待ち |
| ゴツゴツメット | 73 | 72 | 7 | ステルスロック・ボディプレス、おみとおし。中、B1c被弾 |
| こだわりハチマキ | 62 | 59 | 25 | はたきおとす・おんがえし、おみとおし等。大、B1d |
| こだわりメガネ | 52 | 49 | 21 | めざめるパワー・フリーズドライ、きんちょうかん等。大、B1d |
| しんかのきせき | 30 | 28 | 4 | ねむる・ナイトヘッド、ねんちゃく。中、受動補正を分離 |
| ブーストエナジー | 20 | 20 | 7 | はたきおとす・アンコール。大、該当特性と場の寿命待ち |
| ひかりのねんど | 17 | 16 | 0 | 壁技、おみとおし。中、場の壁対応待ち |
| しろいハーブ | 15 | 13 | 8 | アクロバット等、かるわざ。中〜大、能力変化段階の構築後 |
| ふうせん | 9 | 9 | 2 | 設置技と接地・破裂。大、B2前後で独立 |
| じゃくてんほけん | 7 | 7 | 3 | ボディプレス等。中、B1c被弾後の能力変化 |
| せんせいのツメ | 2 | 2 | 2 | 残る技・特性判定、順序と乱数の固定。中、B1d |
| レッドカード | 3 | 3 | 0 | 強制交代競合、ボディプレス等。大、保留 |
| かいがらのすず | 0 | 0 | 0 | 今回のセット増分は0。技全体のダメージ集約が必要。中、B1cの次段。B1c-1aで再確認：Frontier 2,040セットは0（Battle Tent 1、Trainer Hill 8は対象外）。 |
| たつじんのおび | 1 | 1 | 0 | 最終補正の効果条件。小、補正拡張の対照用 |

[出現頻度CSV](frequency.csv) に全190品目と検出した主な制約、[セットCSV](frontier.csv) に個体セットを収録。フォーム・ギミック品の一部は種族とロスター次第なので、確定未対応として足さない。静的な未対応表示の品目では870セットが検出された。残る対戦全体の正規化・未生成はこの集計値に含まれない。

## ITM-PLAN-002

| 段階 | 対象と範囲 | GCとExporter／プロトコル | 必須の参照比較 |
|---|---|---|---|
| B1c-0 | **B1c-0a済み（仕様・参照22件・V20設計、実装なし）**。いのちのたまのみ。技の最終補正と技1回分のHP減少を一組で提供 | `BMSRC_ITEM` はV19で威力段階のみ。次版で最終補正段階の品ソースを解禁し、`BMOD_FLOORED` で1.3の4.12丸めを再利用。技コンテキストに命中／被弾記録と実行可否、一度だけ行う技終了Hook。HP減少の分母と条件は正規化して出力。マジックガード・ちからずくが未実装／未出力なら厳密には拒否。固定ダメージ、未来攻撃、踊り子等の未対応技・能力は現行ゲートを維持 | 成功、失敗、溜め、反動待機、みがわり、範囲・連続、行動者ひんし。ちからずくによる後半スキップとマジックガードはExpansion参照を先に固定 |
| B1c-1 | 技終了のかいがらのすず。受動補正だけのたつじんのおびは別に試験 | すずは別の値源（技全体の実ダメージ量／分母）と回復可否。生存者、耐久・みがわり、最低回復、反動・ドレインの後、交代の前を独立に実証。たつじんは実効相性の述語 | 2〜5ヒット、複数対象、過剰ダメージ、0／1ダメージ、みがわり、満タン、回復禁止。盗んだ当該技で発動するケースはB2。**B1c-1a済み（仕様・参照34件・失敗先行17件、実装なし）**：値源は既存 `MoveContext.lost`（技全体・全対象・味方込み・過剰分除外・みがわりは残HPまで）でExpansionの `savedDmg` と一致。V21で `BIHP_HEAL_DEALT` を技終了に追加する案。[仕様](../shell-bell.md)。**B1c-1b済み（V21実装、GC Native・Expansion参照・Exporter。Dolphin・JoyBusはB1c-1c）**：失敗先行17件がすべて開始・成功、`BcMoveEnd {origin, landed, lost}` で既存の技終了フックを再利用、いのちのたまは不変。[実装](../shell-bell.md#11-m4-b1c-1b-implementation-and-verification) |
| B1c-2 | ゴツゴツメットを被弾側Hookの初例にする | ヒット側の接触・HP事実、ひんし直前後、対象から行動者への間接ダメージ、パッド・えんかく等のゲート。対象がひんしでも発動する例を維持 | さめはだとの相対順、後続打ミス、身代わり、所持者・攻撃者のひんし、範囲＋接触。**B1c-2a済み（参照22件・失敗先行20件・ゲート分析、実装なし）**：Expansionの挙動はコードからの予測とすべて一致（最大HP÷6・最低1、打撃ごと、さめはだ等の後、所持者ひんしでも発動、わるあがきは反動の後）。V22形式・Exporterゲート・GCのフック位置は暫定。[仕様](../rocky-helmet.md)。**B1c-2b済み（V22実装、GC Native・Expansion参照・Exporter。Dolphin・JoyBusはB1c-2c）**：`BITIME_CONTACT_HIT` と `BIHP_DAMAGE_ATTACKER`（攻撃側の最大HP÷6、最低1）を `hit_aftermath` の接触特性の後に追加。`EV_ITEM_DAMAGE` を user=所持者・target=攻撃側で再利用。わるあがきの反動はV22のみ接触処理の前（V11〜V21は不変）。Exporterは規則B（所持者ごとに攻撃し得る個体の特性で判定）。失敗先行20件すべて開始・成功。[実装](../rocky-helmet.md#12-m4-b1c-2b-implementation-and-verification) |
| B1c-3 | じゃくてんほけん、対応できる単純な被弾能力きのみ | 実際の被弾・相性・技カテゴリ、既存能力段階処理と消費を組む。双方の段階上限、所持者の生存を検証。耐性きのみはダメージ前後の二段階なので別にする | 弱点、無効、身代わり、ばけのかわ、両方上限／片方上限、連続被弾。**B1c-3草案（仕様調査・設計のみ、未承認、実装・試験なし）**：ほけんはメットと同じ `MOVEEND_ITEM_EFFECTS_TARGET`（打撃ごと、所持者ひんしなら不発、+6でも消費とコードから予測）、アッキ／タラプは技1回の後の `MOVEEND_KEE_MARANGA_HP_THRESHOLD_ITEM_TARGET`（上限なら不発・保持、ちからずくで飛ばされる）。V23で `BITEM_STAGE` 1種と2タイミング、イベントは既存の `EV_STAGE`＋`EV_ITEM_CONSUMED` を提案。実測：ほけん7セットは対応後に全持ち物オフを回避（7/7）、完全strictは0のまま。アッキはしゅうかくで0。タイプ反応品4種はロードマップ外のため対象外。[草案](../weakness-policy.md)。**B1c-3a（参照試験・失敗先行、実装なし）**：Expansion参照31件（ほけん18、アッキ／タラプ13）実測。+6/+6でもほけん消費、きのみは上限で保持。草案と相違：ばけのかわ／アイスフェイスで防いでもきのみは消費。くだけるよろい・じきゅうりょく等はアッキの消費を変えるためゲート候補。V22全2,040セット基準：built 1,996／items 1,188／strictItems 1,188／strictAll 133。GC失敗先行37件（現状すべて開始時拒否）・拒否30件。[B1c-3a](../weakness-policy.md#14-m4-b1c-3a-references-failing-first-cases-gates-2026-12-09)。**B1c-3b済み（V23実装、GC Native・Expansion参照・Exporter。Dolphin・JoyBusはB1c-3c）**：`BITEM_STAGE` は3品の形だけを受理。ほけんは打撃ごと（`BITIME_TARGET_HIT`）、きのみは技の後に1回（`BITIME_MOVE_DAMAGED`）。`BcMoveEnd` に対象ごとの本体命中・身代わり命中・実HP損失を分けて記録。イベントは `EV_STAGE`（`.item`）と `EV_ITEM_CONSUMED` を再利用。失敗先行37件・拒否30件成功。2,040セット：items 1,188→1,195、strictItems 1,188→1,195、strictAll 133のまま。[実装](../weakness-policy.md#15-m4-b1c-3b-implementation-and-verification-2026-12-10)。**B1c-3c済み（Dolphin・JoyBus統合検証）**：対戦56件・strict拒否12件、GC Nativeと全行一致。GC画面で3品の名前が出ない不具合を修正（戦闘処理は変更なし）。[記録](../weakness-policy.md#16-m4-b1c-3c-v23-on-the-gba--gc-path-dolphin-joybus) |
| B1d-0 | **方針C（2026-12-17承認）**。検証基盤の強化とE1（Exporterのみ：めざめるパワー、おんがえし、やつあたり、ビーストブースト、急所特性4種）の参照・仕様。実装なし | 戦闘処理・Request形式は変更しない。E1は既存記録（通常技、`BABIL_KO_STAT`、特性なし）への静的変換。旧版（V11〜V22）の出力は変えない方針（[仕様](../b1d0-e1-spec.md)） | 機能別コーパス、件数・終了状態の自動照合、拒否試験、Dolphinログの戦闘別検証、2,040セットの網羅チェック、異常系セルフテスト44件。E1参照 `gc_e1_reference.c` |
| B1d | E7 行動制限の共通基盤：こだわりスカーフ／ハチマキ／メガネ、とつげきチョッキ、ちょうはつ、アンコール、かなしばり、いちゃもん | チョッキは特防と技制限を同時提供。こだわりは選択・実行・交代で固定スロットを検査。合法行動の再評価、AI、UI、実行直前の有効性検査、交代時の解除、使えない技、わるあがきへの切替を共通化。いちゃもんはFrontier 2,040セットに0（検証用） | 交代、失敗・強制実行、技枠変更、Shift／Rotation、全技使用不可からのわるあがき |
| 行動順（後段） | せんせいのツメ、こうこうのしっぽ、イバンのみ（B1dから移動、削除しない） | 順序グループ／乱数を倍率と分ける。再ソート時の消費／表示を同期 | 速度同値、トリックルーム、優先度技 |
| E8 | 回復・ねむり | 共通の回復処理と、技ごとの状態（ねむる、はねやすめ等）を分離 | 満タン、回復禁止、ねむり中の行動 |
| B2 | 制約＋除去 → 奪取・交換 → 再取得と抑制を分割 | 現在品の系譜と理由、受渡し双方向の資格、履歴、動的効果の再解決。カードとボタンは別の強制交代競合段階。Resultの永続化は通常戦の契約を実装する時点 | 同じ技で交換・取得した品が発動する例、復元・消費・破壊を区別。B1dの固定解除、引継ぎ、再接続も確認 |

方針C以降の順序：B1d-0 → E1のExporter実装 → B1d（E7）→ 行動順の後段 → E8 → 実測率でE3/E6を再評価。

`INFERRED`（設計）。「小」は既存入口を使う補正中心、「中」は新しいチェックポイント＋参照ケース、「大」は複数の状態遷移と既存UI・AI・Result等の検証を伴う。B1cの初回に持ち物交換、カード／ボタン、ふうせん、こだわり、全天候・フィールド品を入れない。既存形式のPivotを止める変更の前に、後続の行動へ再開する既存試験を固定する。[最終補正の定義](https://github.com/koziyagoukei/PokeEm-expansion-CanuseJP-GC/blob/2d1e107ad820a3b0a601af968b49856f74151ee1/src/battle_util.c#L7811) · [すずといのちのたまの条件](https://github.com/koziyagoukei/PokeEm-expansion-CanuseJP-GC/blob/2d1e107ad820a3b0a601af968b49856f74151ee1/src/battle_hold_effects.c#L494) · [技終了の専用段階](https://github.com/koziyagoukei/PokeEm-expansion-CanuseJP-GC/blob/2d1e107ad820a3b0a601af968b49856f74151ee1/src/battle_move_resolution.c#L4877) · [品ソースの許可ステージ](https://github.com/koziyagoukei/gba-gc-extension/blob/44c51538c7e5efbeb27bee91d5cc8a0a89cab14b/protocol/battle_protocol.c#L105) · [既存4.12変換](https://github.com/koziyagoukei/gba-gc-extension/blob/44c51538c7e5efbeb27bee91d5cc8a0a89cab14b/gamecube/battle/battle_modifiers.c#L120)

通信は追加レコードを既存上限の4件に収めれば対戦パケット形式の上限を増やす必要がない。1個体に1件追加で最大12個体×8 B＝96 Bの増分、実際のJoyBusフレーム境界で再計測する。V19までのレコードと意味は維持し、新しい種類／ステージは次の版とcapabilityで拒否・交渉する。B2の系譜や結果の永続化はこの見積もりの外。[持ち物ブロックとレコード長](https://github.com/koziyagoukei/gba-gc-extension/blob/44c51538c7e5efbeb27bee91d5cc8a0a89cab14b/protocol/battle_protocol.h#L447) · [最大Requestの式](https://github.com/koziyagoukei/gba-gc-extension/blob/44c51538c7e5efbeb27bee91d5cc8a0a89cab14b/protocol/battle_protocol.h#L659)
