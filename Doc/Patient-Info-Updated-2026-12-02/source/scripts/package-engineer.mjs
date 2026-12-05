import { cpSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { resolve, join } from 'node:path';
import assert from 'node:assert/strict';

// Package the current build only; never overwrite earlier dated deliveries.
const source = resolve('.');
const target = resolve('..');
const html = readFileSync(join(source, 'dist/index.html'), 'utf8');
assert(!/<script[^>]+src=|<link[^>]+rel="stylesheet"/.test(html), 'External JS/CSS found');
assert(!/localStorage|sessionStorage|indexedDB/.test(html), 'Unexpected browser persistence');
const fonts = [...html.matchAll(/data:font\/otf;base64,([A-Za-z0-9+/=]+)/g)].map(m => Buffer.from(m[1], 'base64'));
for (const name of readdirSync(join(source, 'app/fonts'))) {
  assert(fonts.some(font => font.equals(readFileSync(join(source, 'app/fonts', name)))), `Missing embedded font: ${name}`);
}
const assets = [...new Set(html.match(/assets\/[\w-]+\.png/g))];
for (const asset of assets) assert(existsSync(join(source, 'dist', asset)), asset);
for (const [folder, lang, title] of [
  ['English', 'en', 'Patient Info · English · 2026-12-02'],
  ['Chinese', 'zh-CN', '患者信息 · 中文版 · 2026-12-02'],
]) {
  const destination = join(target, folder);
  mkdirSync(join(destination, 'assets'), {recursive:true});
  const output = html.replace('<html lang="en">', `<html lang="${lang}">`)
    .replace(/<title>.*?<\/title>/, `<title>${title}</title>`);
  writeFileSync(join(destination, 'index.html'), output);
  for (const asset of assets) cpSync(join(source, 'dist', asset), join(destination, asset));
}
for (const [from,to] of [['README.md','Engineering-Notes.md'],['DEMO交互说明.md','使用说明.md'],['UI-SPEC.md','布局与字号规格.md']])
  cpSync(join(source,from),join(target,to));
writeFileSync(join(target,'index.html'), `<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Patient Info · 2026-12-02</title><style>body{margin:0;background:#171719;color:#f4f4f5;font:18px/1.7 system-ui,sans-serif}main{max-width:680px;margin:12vh auto;padding:32px}h1{font-size:30px}a{display:inline-block;padding:14px 28px;margin:12px 16px 12px 0;border:1px solid #827996;border-radius:8px;color:white;background:#49415f;text-decoration:none}p{color:#c4c5cd}</style></head><body><main><h1>Patient Info · 2026-12-02</h1><p>中英文离线演示 / Bilingual offline demo</p><a href="Chinese/index.html">打开中文版</a><a href="English/index.html">Open English Version</a><p>保留完整文件夹，无需联网或安装。默认画布1024 × 600；模拟控件位于屏幕下方。</p><p>Keep this folder intact. No internet or installation required. Demo controls are below the 1024 × 600 display.</p><p>数据和USB均为模拟；刷新网页重置演示。<br>Data and USB operations are simulated. Reloading resets the demo.</p></main></body></html>`);
console.log(`Bilingual offline HTML: ${target}\nEmbedded fonts verified: ${fonts.length}\nReferenced images per language: ${assets.length}`);
