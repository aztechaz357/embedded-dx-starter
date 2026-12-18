## 関連 Issue

Closes #

## 変更内容

<!-- 何を・なぜ変更したかを簡潔に。対象レイヤー（01_app / 02_middleware / 03_hal / 04_hardware / library / main / その他）も明記 -->

-

## テスト

<!-- 追加・更新したテストと、Issue の受入条件との対応 -->

-

## チェックリスト

- [ ] CMake のレイヤー依存違反がない（許可されていない `#include` を追加していない）
- [ ] `library`・`01_app`・`02_middleware`・`03_hal/include` に `<stdbool.h>` 以外の標準ヘッダを追加していない
- [ ] 受入条件を GoogleTest で検証した（先にテストを書いた）
- [ ] `just all`（fmt-check → lint → test → cov → wave → docs）がローカルで通過した
- [ ] 必要に応じて Doxygen コメント・README を更新した
