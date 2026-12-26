# 開発のルール

用語の意味は [用語集](GLOSSARY.md) にまとめています。

## feature ブランチで開発する

**`main` に直接コミットしません。** 文書だけの小さな変更も含めて、必ず feature ブランチを切って開発します。

1. 最新の `main` から feature ブランチを切る

   ```sh
   git fetch origin
   git switch -c feat/scenario --no-track origin/main
   ```

2. feature ブランチにコミットして push する
3. [テンプレート](.github/PULL_REQUEST_TEMPLATE.md) に沿って、`main` への PR を作る。対応する Issue があれば `Closes #<番号>` を書く
4. [CI](.github/workflows/ci.yml) がすべて通ったことを確認してからマージする

例外は、[daily-metrics.yml](.github/workflows/daily-metrics.yml) が毎朝行う進捗の自動コミットだけです。

このルールは、GitHub の設定（ruleset `protect-main`）でも守られます。`main` への直接 push・強制 push・削除と、CI が通っていない PR のマージはできません。自動コミットは、例外として許可した専用の鍵（deploy key `daily-metrics`）で push します。
CI のジョブの名前を変えるときは、ruleset の必須チェックの名前も合わせて変えてください。

## ブランチの名前

`<種類>/<内容を表す短い英語>` にします。単語は `-` でつなぎます。種類はコミットメッセージの先頭と同じです。

| 種類 | 使うとき | 例 |
|---|---|---|
| `feat/` | 機能の追加・改善 | `feat/fault-injection` |
| `fix/` | 不具合の修正 | `fix/fever-axis` |
| `docs/` | 文書だけの変更 | `docs/glossary-ctx` |
| `refactor/` | 動作を変えない、ソースの整理 | `refactor/layered-architecture` |
| `test/` | テストだけの変更 | `test/jstqb-test-levels` |
