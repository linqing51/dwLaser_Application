# 发布清单：app/v4.1a0b2

> 依据 `AI_RULES.md` 第 19 章 19.9（发布证据归档落点）与 19.10（测试 tag 与发布 tag 区分）编写。
> **本清单为事后补录**：tag 与二进制均未改动，构建证据字段标注「来源缺失」，补齐前不得据此声称构建可复现。

## 1. 版本与 tag（均已核实）

| 字段 | 值 |
|---|---|
| tag | `app/v4.1a0b2`（annotated） |
| tag 对象 | `d4a0585423542e1bcd2f6e0875524504c3daeb67` |
| 指向提交 | `3c9f10974e9b0d43cdb722320b6fac3c2514603b` |
| tag 名称 | `APP release 4.1a0b2` |
| 打标时间 | 2026-11-29 18:11:55 +08:00 |
| 提交时间 | 2026-11-29 18:11:49 +08:00 |
| 提交标题 | feat(version): APP/Bootloader分离tag发布版本与发布门禁 |
| 目标 | app |
| 发布性质 | 正式发布，已批量部署（2026-12-11 所有者确认，见 `AI_RULES.md` 19.10） |

## 2. 构建证据（来源缺失，待补）

| 字段 | 值 | 说明 |
|---|---|---|
| hex 文件名 / 大小 / SHA256 | 来源缺失 | 当时未归档到 `release/<tag>/`，仓库 `.gitignore` 不收二进制 |
| map 文件名 / 大小 / SHA256 | 来源缺失 | 同上 |
| 构建日志文件名 / 路径 | 来源缺失 | 构建日志为 `gitignore` 产物，未随发布提交保存 |
| 构建参数 | 来源缺失 | 需当时使用的 `build.ps1` 参数或 UV4 命令行 |
| 编译器版本（`armcc --vsn` 原文） | 来源缺失 | 按 16.6 只要求 `ARM Compiler 5.06`，具体 update/build 号需实测记录 |
| 证据存放位置 | 来源缺失 | 需指明现场部署包或离线归档位置 |

## 3. 字段补齐方式

1. 若能取得当时部署出去的 hex/map（现场部署包、产线归档或离线备份），记录文件名、字节大小与 SHA256，并注明取得途径。
2. 构建日志与编译器版本若已不可得，保留「来源缺失」并在本清单注明「不可得」，不得推测填写。
3. 补齐时不得移动、删除、重打 `app/v4.1a0b2`（19.5）；只允许向本清单追加内容，并记录补齐日期。

## 4. 补录记录

| 日期 | 动作 | 说明 |
|---|---|---|
| 2026-12-11 | 建立清单 | 事后补录，仅核实 tag 与提交坐标；构建证据字段标注来源缺失 |
| 2026-12-18 | 补打 tag | 所有者裁决：原 tag ref 已不在本地与远端，按本清单第 1 节记录的提交 `3c9f1097` 重新打 annotated tag（名称 `APP release 4.1a0b2`，tag 对象 `8a23c459a71bcd07bce427cbd24001ab63b5b710`，打标时间 2026-12-18 12:53:04 +08:00），已推送 origin；tag 对象变更，指向提交与二进制未变，第 1 节原 tag 对象与打标时间为历史记录 |

## 产物补录（2026-12-27）

- 第 2 节原标注"来源缺失"。本次在 tag 提交 `3c9f1097` 的独立工作树重做 release 构建补齐二进制：
  - 构建方式：该 tag 尚无 `tools/build.ps1`（`tools/` 目录不存在），直接用 `UV4.exe -r <uvprojx> -j0 -o build_a0b2_rebuild.log`（工作目录 MDK-ARM），设 `$env:FW_RELEASE_BUILD='1'`；UV4 exit=1（warning 级），`0 Error(s), 2 Warning(s)`。
  - `gen_version: target=app app=4.1a0b2 app_tag=app/v4.1a0b2 app_exact=1 boot=2.4 boot_exact=0 dirty=0`、`RELEASE CHECK PASSED`。
  - `Program Size: Code=280716 RO-data=199388 RW-data=1712 ZI-data=126980`。
  - 现目录产物：`MCU_Application.hex` 1351811 B / `E65AB12F13521AF51C186B…`、`MCU_Application.bin` 480580 B（`fromelf --bin` 生成）/ `17B9B7A16F98A292E1DF7C…`、`MCU_Application.axf` 3510864 B / `872DCA1AA83EF0863A260F…`、`MCU_Application.map` 1724799 B / `873187D839F660D05C4E19…`。
  - **本目录四件为"重建件"，不是 2026-11 现场部署的原件**：第 2 节未记录当次大小/哈希（来源缺失），故无法用大小或哈希证明与部署件字节一致。其价值是"该 tag 可按 19.3 门禁复现构建"，以及日后若取得现场原件可比对 `Program Size`。