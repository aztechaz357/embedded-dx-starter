# リポジトリ全体のタスク（C 版・Rust 版それぞれのタスクは各フォルダの justfile）
#   just trace        USDM から要求仕様書・仕様書・トレーサビリティマトリクスを生成し、設計書の生成ブロックを更新する
#   just trace-check  生成物が最新か・トレース漏れがないかを検査する（CI と同じ）
#   just trace-xlsx   上記に加えて Excel（build/spec/usdm.xlsx）も出力する
#   just glossary     文書の英字の略語が、用語集（GLOSSARY.md）で定義されているかを検査する（CI と同じ）
#   just animations   動作の説明アニメーション（tools/animations）を書き出す
#   just github-env   .env のトークンと Project URL を GitHub の Secret / Variable に登録する

set windows-shell := ["powershell.exe", "-NoLogo", "-NoProfile", "-Command"]

default:
    @just --list

# 要求仕様書・仕様書・トレーサビリティマトリクスを生成する
trace:
    uv run --script spec/tools/trace.py

# トレース漏れ・生成物の古さを検査する（CI と同じ）
trace-check:
    uv run --script spec/tools/trace.py --check

# Excel（build/spec/usdm.xlsx）も出力する
trace-xlsx:
    uv run --script spec/tools/trace.py --xlsx build/spec/usdm.xlsx

# 文書の英字の略語が、用語集（GLOSSARY.md）で定義されているかを検査する（CI と同じ）
glossary:
    uv run --script tools/glossary/check_glossary.py

# 動作の説明アニメーションを tools/animations/build に書き出す（例: just animations vf-overload --quality high）
animations *args:
    uv run --project tools/animations render-animations {{args}}

# .env の ADD_TO_PROJECT_PAT / PROJECT_URL を GitHub の Secret / Variable に登録する
github-env:
    uv run --script scripts/github_env.py

# .env に値が入っているかだけを確認する（GitHub には送らない）
github-env-check:
    uv run --script scripts/github_env.py --check
