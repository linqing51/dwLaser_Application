/* dwLaser HMI Twin - browser renderer and control surface */
(() => {
  'use strict';

  const canvas = document.getElementById('screen');
  const frontCtx = canvas.getContext('2d');
  let ctx = frontCtx;
  const backCanvas = document.createElement('canvas');
  const backCtx = backCanvas.getContext('2d');
  const W = 1024, H = 600;

  let model = null;
  let state = null;
  let selectedPage = 0;
  let follow = true;
  let lastStateVersion = -1;
  let lastModelVersion = -1;
  let pageStateCache = new Map();
  let frameTimer = null;
  let stateTimer = null;
  let controlListPage = -1;
  let controlFilter = '';
  let localPress = new Map();
  let flashUntil = 0;
  let renderPending = false;

  // 合并同一帧内的多次重绘请求，避免轮询、图片加载和按键反馈各自触发整屏重画。
  function scheduleRender() {
    if (renderPending) return;
    renderPending = true;
    requestAnimationFrame(() => {
      renderPending = false;
      render();
    });
  }

  const imgCache = new Map();
  const $ = id => document.getElementById(id);

  function toast(msg) {
    const t = $('toast');
    if (!t) return;
    t.textContent = msg;
    t.classList.add('show');
    clearTimeout(t._timer);
    t._timer = setTimeout(() => t.classList.remove('show'), 2200);
  }

  function esc(s) {
    return String(s == null ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;').replace(/'/g, '&#39;');
  }

  function pageById(id) {
    if (!model) return null;
    for (const p of model.pages) if (p.id === id) return p;
    return null;
  }

  function pageByName(name) {
    if (!model) return null;
    for (const p of model.pages) if (p.name === name) return p;
    return null;
  }

  function controlById(page, id) {
    if (!page) return null;
    for (const c of page.controls) if (c.id === id) return c;
    return null;
  }

  function controlByName(page, name) {
    if (!page) return null;
    for (const c of page.controls) if (c.name === name) return c;
    return null;
  }

  function defaultState(c) {
    return {
      id: c.id, text: c.text || '', value: c.value || 0, floatValue: c.value || 0,
      visible: c.visible !== false, enabled: c.enabled !== false, pressed: !!c.pressed,
      focus: false, frame: '', fore: c.fore || '', back: c.back || ''
    };
  }

  function stateMapFor(pageId, controls) {
    const map = new Map();
    if (controls && controls.length) {
      for (const s of controls) map.set(s.id, s);
    } else {
      const cached = pageStateCache.get(pageId);
      if (cached) for (const s of cached) map.set(s.id, s);
    }
    return map;
  }

  function cssColor(v, fallback) {
    if (!v) return fallback;
    const s = String(v).trim();
    if (s.indexOf(';') >= 0) {
      const p = s.split(';');
      if (p.length >= 3) return 'rgb(' + p[0] + ',' + p[1] + ',' + p[2] + ')';
    }
    if (s.charAt(0) === '#') return s;
    if (s === 'transparent') return 'transparent';
    if (s.indexOf('rgb') === 0) return s;
    return s;
  }

  function num(v, d) {
    const n = Number(v);
    return Number.isFinite(n) ? n : d;
  }

  function attr(c, key, d) {
    return c.attrs && c.attrs[key] !== undefined ? c.attrs[key] : d;
  }

  function getImg(url) {
    if (!url) return null;
    let e = imgCache.get(url);
    if (!e) {
      e = { img: new Image(), loaded: false, failed: false };
      imgCache.set(url, e);
      e.img.onload = () => {
        e.loaded = true;
        if (e.img.width === 0) e.failed = true;
        scheduleRender();
      };
      e.img.onerror = () => { e.failed = true; scheduleRender(); };
      e.img.src = url;
    }
    return e.loaded && !e.failed ? e.img : null;
  }

  function drawImage(url, x, y, w, h) {
    const img = getImg(url);
    if (!img) return false;
    try { ctx.drawImage(img, x, y, w, h); return true; } catch (e) { return false; }
  }

  function drawCrop(url, sx, sy, sw, sh, x, y, w, h) {
    const img = getImg(url);
    if (!img) return false;
    try {
      const cw = Math.min(sw, img.naturalWidth > 0 ? img.naturalWidth : img.width);
      const ch = Math.min(sh, img.naturalHeight > 0 ? img.naturalHeight : img.height);
      const cx = Math.max(0, Math.min(sx, (img.naturalWidth > 0 ? img.naturalWidth : img.width) - cw));
      const cy = Math.max(0, Math.min(sy, (img.naturalHeight > 0 ? img.naturalHeight : img.height) - ch));
      ctx.drawImage(img, cx, cy, cw, ch, x, y, w, h);
      return true;
    } catch (e) { return false; }
  }

  // 部分老页面在 .tft 中记录为 800×600，但背景整页图和控件坐标实际是
  // 1024×600。若把 1024 图硬缩到 800，背景按键会整体左移，按下态贴图
  // 仍按控件坐标绘制，看起来就像“按下的键错位”。这里以已经加载的背景
  // 图自然尺寸为准，至少保证背景与控件使用同一坐标系。
  function pageCanvasSize(page) {
    if (page && page.bg) {
      const e = imgCache.get(page.bg);
      if (e && e.loaded && !e.failed && e.img.naturalWidth > 0) {
        return {
          w: Math.max(page.w, e.img.naturalWidth),
          h: Math.max(page.h, e.img.naturalHeight)
        };
      }
    }
    return { w: page.w, h: page.h };
  }

  function fillPageBg(page, size) {
    const bgc = cssColor(page.bgColor, '#000000');
    ctx.fillStyle = bgc;
    ctx.fillRect(0, 0, size.w, size.h);
    if (page.bg) {
      const e = imgCache.get(page.bg);
      if (e && e.loaded && !e.failed && e.img.naturalWidth > 0) {
        ctx.drawImage(e.img, 0, 0, e.img.naturalWidth, e.img.naturalHeight);
      } else if (!drawImage(page.bg, 0, 0, page.w, page.h)) {
        // Background image may still be loading; keep the configured colour.
      }
    }
  }

  function drawText(c, s) {
    if (!s.visible) return;
    const x = num(attr(c, 'xOffset', 0), 0);
    const y = num(attr(c, 'yOffset', 0), 0);
    const w = num(attr(c, 'width', 0), 0);
    const h = num(attr(c, 'height', 0), 0);
    const text = s.text != null ? s.text : (c.text || '');
    if (!text) return;
    const shown = attr(c, 'password', '0') === '1' ? String(text).replace(/./g, '*') : String(text);
    const showBg = attr(c, 'show_bk', '0') === '1' || attr(c, 'show_bkg_style', '0') !== '0';
    if (showBg && w > 0 && h > 0) {
      ctx.fillStyle = cssColor(s.back || attr(c, 'bkg_color', attr(c, 'bk_color', '')), '#000000');
      ctx.fillRect(x, y, w, h);
    }
    const fontId = String(c.font == null ? 5 : c.font);
    const fh = (model && model.fonts && model.fonts[fontId]) ? model.fonts[fontId] : 18;
    ctx.save();
    ctx.font = '700 ' + Math.max(8, fh) + 'px "Myriad Pro", "Segoe UI", "Microsoft YaHei", sans-serif';
    ctx.fillStyle = cssColor(s.fore || attr(c, 'fore_color', attr(c, 'font_color_up', '')), '#e6edf3');
    const align = num(attr(c, 'text_align', 0), 0);
    ctx.textAlign = align === 1 ? 'center' : (align === 2 ? 'right' : 'left');
    const valign = num(attr(c, 'text_align_v', 0), 0);
    ctx.textBaseline = valign === 1 ? 'middle' : (valign === 2 ? 'bottom' : 'top');
    let tx = x;
    if (align === 1) tx = x + w / 2;
    else if (align === 2) tx = x + w;
    let ty = y;
    if (valign === 1) ty = y + h / 2;
    else if (valign === 2) ty = y + h;
    if (!s.enabled) ctx.globalAlpha = 0.55;
    ctx.fillText(shown, tx, ty);
    ctx.restore();
  }

  function drawLine(c) {
    const x0 = num(attr(c, 'x0', 0), 0), y0 = num(attr(c, 'y0', 0), 0);
    const x1 = num(attr(c, 'x1', 0), 0), y1 = num(attr(c, 'y1', 0), 0);
    ctx.save();
    ctx.strokeStyle = cssColor(attr(c, 'pen_color', '255;255;255'), '#ffffff');
    ctx.lineWidth = Math.max(1, num(attr(c, 'pen_width', 1), 1));
    ctx.beginPath();
    ctx.moveTo(x0, y0);
    ctx.lineTo(x1, y1);
    ctx.stroke();
    ctx.restore();
  }

  function drawButton(c, s) {
    if (!s.visible) return;
    const x = num(attr(c, 'xOffset', 0), 0);
    const y = num(attr(c, 'yOffset', 0), 0);
    const w = num(attr(c, 'width', 0), 0);
    const h = num(attr(c, 'height', 0), 0);
    const pressed = !!s.pressed || localPress.get(c.id);
    const cutDown = attr(c, 'cut_down', '0') === '1';
    const cutUp = attr(c, 'cut_up', '0') === '1';
    let drew = false;

    if (pressed && c.assetDown) {
      const sx = num(attr(c, 'cut_down_offset_x', x), x);
      const sy = num(attr(c, 'cut_down_offset_y', y), y);
      drew = cutDown ? drawCrop(c.assetDown, sx, sy, w, h, x, y, w, h) : drawImage(c.assetDown, x, y, w, h);
    } else if (!pressed && c.assetUp) {
      const sx = num(attr(c, 'cut_up_offset_x', x), x);
      const sy = num(attr(c, 'cut_up_offset_y', y), y);
      drew = cutUp ? drawCrop(c.assetUp, sx, sy, w, h, x, y, w, h) : drawImage(c.assetUp, x, y, w, h);
    }

    if (pressed && !drew) {
      ctx.save();
      ctx.fillStyle = 'rgba(56,211,159,.20)';
      ctx.strokeStyle = 'rgba(56,211,159,.85)';
      ctx.lineWidth = 1;
      ctx.fillRect(x + 1, y + 1, Math.max(0, w - 2), Math.max(0, h - 2));
      ctx.strokeRect(x + 1.5, y + 1.5, Math.max(0, w - 3), Math.max(0, h - 3));
      ctx.restore();
    }

    const showText = attr(c, 'show_text_state', '0') === '1';
    if (showText) {
      const txt = pressed ? attr(c, 'text_state_down', '') : attr(c, 'text_state_up', '');
      if (txt) {
        const fontId = String(c.font == null ? 5 : c.font);
        const fh = (model && model.fonts && model.fonts[fontId]) ? model.fonts[fontId] : 18;
        ctx.save();
        ctx.font = '700 ' + Math.max(8, fh) + 'px "Myriad Pro", "Segoe UI", "Microsoft YaHei", sans-serif';
        ctx.fillStyle = cssColor(pressed ? attr(c, 'font_color_down', '') : attr(c, 'font_color_up', ''), '#ffffff');
        ctx.textAlign = 'center';
        ctx.textBaseline = 'middle';
        if (!s.enabled) ctx.globalAlpha = 0.55;
        ctx.fillText(txt, x + w / 2, y + h / 2);
        ctx.restore();
      }
    }

    if (!s.enabled) {
      ctx.save();
      ctx.fillStyle = 'rgba(0,0,0,.38)';
      ctx.fillRect(x, y, w, h);
      ctx.restore();
    }
  }

  function drawProgress(c, s) {
    if (!s.visible) return;
    const x = num(attr(c, 'xOffset', 0), 0);
    const y = num(attr(c, 'yOffset', 0), 0);
    const w = Math.max(1, num(attr(c, 'width', 0), 1));
    const h = Math.max(1, num(attr(c, 'height', 0), 1));
    const min = num(attr(c, 'min_value', 0), 0);
    const max = num(attr(c, 'max_value', 100), 100);
    const val = num(s.value, c.value || 0);
    let ratio = max > min ? (val - min) / (max - min) : 0;
    ratio = Math.max(0, Math.min(1, ratio));

    const backUrl = attr(c, 'bkg_image_path', '');
    if (backUrl) {
      const u = '/assets/' + backUrl.replace(/\\/g, '/').split('/').map(encodeURIComponent).join('/');
      if (!drawImage(u, x, y, w, h)) {
        ctx.fillStyle = cssColor(s.back || attr(c, 'bkg_color', ''), '#888');
        ctx.fillRect(x, y, w, h);
      }
    } else {
      ctx.fillStyle = cssColor(s.back || attr(c, 'bkg_color', ''), '#808080');
      ctx.fillRect(x, y, w, h);
    }

    const foreUrl = attr(c, 'fore_image_path', '');
    if (attr(c, 'progress_style', '0') === '1') {
      const fh = h * ratio;
      if (foreUrl) drawImage('/assets/' + foreUrl.replace(/\\/g, '/').split('/').map(encodeURIComponent).join('/'), x, y + h - fh, w, fh);
      else {
        ctx.fillStyle = cssColor(s.fore || attr(c, 'fore_color', ''), '#00ff00');
        ctx.fillRect(x, y + h - fh, w, fh);
      }
    } else {
      const fw = w * ratio;
      if (foreUrl) drawImage('/assets/' + foreUrl.replace(/\\/g, '/').split('/').map(encodeURIComponent).join('/'), x, y, fw, h);
      else {
        ctx.fillStyle = cssColor(s.fore || attr(c, 'fore_color', ''), '#00ff00');
        ctx.fillRect(x, y, fw, h);
      }
    }
    if (attr(c, 'show_text', '0') === '1' || attr(c, 'show_percent', '0') === '1') {
      const fontId = String(c.font == null ? 5 : c.font);
      const fh = (model && model.fonts && model.fonts[fontId]) ? model.fonts[fontId] : 18;
      ctx.save();
      ctx.font = '700 ' + Math.max(8, fh) + 'px "Myriad Pro", "Segoe UI", "Microsoft YaHei", sans-serif';
      ctx.fillStyle = cssColor(attr(c, 'text_color', ''), '#ffffff');
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(attr(c, 'show_percent', '0') === '1' ? Math.round(ratio * 100) + '%' : String(val), x + w / 2, y + h / 2);
      ctx.restore();
    }
  }

  function drawImageControl(c, s) {
    if (!s.visible) return;
    const x = num(attr(c, 'xOffset', 0), 0);
    const y = num(attr(c, 'yOffset', 0), 0);
    const w = num(attr(c, 'width', 0), 0);
    const h = num(attr(c, 'height', 0), 0);
    if (!c.asset) return;
    let url = c.asset;
    if (c.attrs && c.attrs.clock === '1') url = c.asset;
    if (!drawImage(url, x, y, w, h)) {
      ctx.save();
      ctx.fillStyle = 'rgba(255,255,255,.06)';
      ctx.fillRect(x, y, w, h);
      ctx.restore();
    }
  }

  function drawAnimation(c, s) {
    if (!s.visible) return;
    const x = num(attr(c, 'xOffset', 0), 0);
    const y = num(attr(c, 'yOffset', 0), 0);
    const w = num(attr(c, 'width', 0), 0);
    const h = num(attr(c, 'height', 0), 0);
    if (!c.asset) return;
    if (!drawImage(c.asset, x, y, w, h)) {
      ctx.save();
      ctx.fillStyle = 'rgba(255,255,255,.06)';
      ctx.fillRect(x, y, w, h);
      ctx.restore();
    }
  }

  function drawControl(c, s) {
    if (!s) s = defaultState(c);
    if (s.visible === false) return;
    switch (c.type) {
      case 'text':
      case 'text_display':
        drawText(c, s);
        break;
      case 'line':
        drawLine(c);
        break;
      case 'button':
        drawButton(c, s);
        break;
      case 'progress':
      case 'meter':
      case 'slider':
        drawProgress(c, s);
        break;
      case 'image':
        drawImageControl(c, s);
        break;
      case 'animation':
        drawAnimation(c, s);
        break;
      default:
        // Unknown control: keep a transparent placeholder so the page still renders.
        break;
    }
  }

  function drawPage(page, states, overlay) {
    if (!page) return;
    const size = pageCanvasSize(page);
    const smap = stateMapFor(page.id, states);
    ctx.save();
    ctx.beginPath();
    ctx.rect(0, 0, size.w, size.h);
    ctx.clip();
    if (!overlay) {
      ctx.clearRect(0, 0, W, H);
      ctx.fillStyle = '#05070a';
      ctx.fillRect(0, 0, W, H);
      fillPageBg(page, size);
    }
    if (page.transparent && !overlay) {
      ctx.fillStyle = 'rgba(10,18,26,.75)';
      ctx.fillRect(0, 0, size.w, size.h);
    }
    for (const c of page.controls) {
      drawControl(c, smap.get(c.id) || defaultState(c));
    }
    ctx.restore();
  }

  function currentViewPage() {
    if (!model) return null;
    if (follow && state) return pageById(state.page);
    return pageById(selectedPage);
  }

  function render() {
    if (!model) return;
    const page = currentViewPage();
    if (!page) return;
    const isLive = state && state.page === page.id;
    if (state && state.controls && isLive) {
      pageStateCache.set(page.id, state.controls);
    }
    const controls = isLive ? state.controls : (pageStateCache.get(page.id) || []);
    const map = stateMapFor(page.id, controls);

    // 双缓冲: 先画到离屏画布, 最后一次性贴到可见画布, 避免整屏重画时出现中间态闪烁.
    const size = pageCanvasSize(page);
    if (backCanvas.width !== size.w || backCanvas.height !== size.h) {
      backCanvas.width = size.w;
      backCanvas.height = size.h;
    }
    const front = ctx;
    ctx = backCtx;
    ctx.clearRect(0, 0, size.w, size.h);
    ctx.fillStyle = '#05070a';
    ctx.fillRect(0, 0, size.w, size.h);

    if (page.transparent && isLive && state.prevPage >= 0 && state.prevControls && state.prevControls.length) {
      drawPage(pageById(state.prevPage), state.prevControls, false);
      drawPage(page, controls, true);
    } else {
      drawPage(page, controls, false);
    }

    // page outline / off-page area
    ctx.save();
    ctx.strokeStyle = 'rgba(120,160,200,.18)';
    ctx.lineWidth = 1;
    ctx.strokeRect(.5, .5, size.w - 1, size.h - 1);
    ctx.restore();

    // local press feedback overlay (short-lived)
    if (Date.now() < flashUntil && state && state.page === page.id) {
      ctx.save();
      ctx.fillStyle = 'rgba(56,211,159,.06)';
      ctx.fillRect(0, 0, size.w, size.h);
      ctx.restore();
    }

    ctx = front;
    frontCtx.clearRect(0, 0, W, H);
    frontCtx.fillStyle = '#05070a';
    frontCtx.fillRect(0, 0, W, H);
    frontCtx.drawImage(backCanvas, 0, 0);

    updateHeader(page, map);
    renderControlList(page);
    const hint = $('screenHint');
    if (hint) hint.classList.toggle('hidden', !!state);
  }

  function updateHeader(page, smap) {
    const size = pageCanvasSize(page);
    $('pageTitle').textContent = page.name;
    $('pageMeta').textContent = size.w + '×' + size.h + ' · ' + page.controls.length + ' controls';
    $('pageText').textContent = '页面 ' + page.id + ' · ' + page.name;
    if (state) {
      $('frameInfo').textContent = '帧计数 ' + state.frameCount + ' · 当前状态版本 ' + state.version;
      $('frozenText').textContent = state.frozen ? '冻结' : '运行';
      $('frozenText').style.color = state.frozen ? 'var(--warn)' : 'var(--muted)';
    }
    if (page) {
      const active = $('pageList').querySelector('.page-item.active');
      if (active) active.classList.remove('active');
      const item = $('pageList').querySelector('[data-page="' + page.id + '"]');
      if (item) item.classList.add('active');
    }
  }

  function renderPageList() {
    if (!model) return;
    const host = $('pageList');
    host.innerHTML = '';
    for (const p of model.pages) {
      const b = document.createElement('button');
      b.className = 'page-item';
      b.dataset.page = p.id;
      b.innerHTML = '<span class="id">#' + p.id + '</span><span class="nm" title="' + esc(p.name) + '">' + esc(p.name) + '</span>';
      b.addEventListener('click', () => {
        selectedPage = p.id;
        const cb = $('followPage');
        if (cb) { cb.checked = false; follow = false; }
        render();
      });
      host.appendChild(b);
    }
    $('pageCount').textContent = model.pages.length;
    render();
  }

  function renderControlList(page) {
    if (!page) return;
    if (controlListPage === page.id && controlFilter === $('ctrlFilter').value.trim()) return;
    controlListPage = page.id;
    controlFilter = $('ctrlFilter').value.trim().toLowerCase();
    const host = $('controlList');
    host.innerHTML = '';
    const items = page.controls.filter(c => {
      if (c.type !== 'button' && c.type !== 'text_display' && c.type !== 'text') return false;
      if (!controlFilter) return true;
      return (c.name || '').toLowerCase().indexOf(controlFilter) >= 0;
    });
    $('ctrlCount').textContent = items.length;
    for (const c of items) {
      const b = document.createElement('button');
      b.className = 'ctrl-item' + (c.type === 'button' ? '' : ' disabled');
      b.title = c.name + ' · id=' + c.id + ' · ' + c.type;
      const s = state && state.page === page.id ? state.controls.find(x => x.id === c.id) : null;
      b.innerHTML = '<span class="cn">' + esc(c.name) + '</span><span class="cm"><span>' + esc(c.type) + '</span><span>id ' + c.id + '</span>' +
        (s && c.type === 'text_display' ? '<span>' + esc((s.text || '').slice(0, 24)) + '</span>' : '') + '</span>';
      if (c.type === 'button') {
        b.addEventListener('click', () => clickControl(page.id, c.id, c.name));
      }
      host.appendChild(b);
    }
  }

  async function api(path, opts) {
    const r = await fetch(path, opts || {});
    const t = await r.text();
    try { return JSON.parse(t); } catch (e) { return { ok: false, error: t }; }
  }

  async function clickControl(page, control, name) {
    if (state && page !== state.page) {
      toast('当前是本地预览页，设备不在该页，未发送按键');
      return;
    }
    localPress.set(control, true);
    flashUntil = Date.now() + 80;
    scheduleRender();
    const r = await api('/api/click?page=' + page + '&control=' + control + (name ? '&name=' + encodeURIComponent(name) : ''), { method: 'POST' });
    if (r && r.ok) {
      toast('发送 ' + (name || ('#' + control)) + ' · style ' + (r.style == null ? '?' : r.style));
    } else {
      toast('按键失败: ' + ((r && r.error) || 'unknown'));
    }
    setTimeout(() => { localPress.delete(control); scheduleRender(); }, 120);
  }

  function hitControl(page, x, y) {
    for (let i = page.controls.length - 1; i >= 0; i--) {
      const c = page.controls[i];
      if (c.type !== 'button') continue;
      if (!c.visible) continue;
      if (c.enabled === false) continue;
      if (attr(c, 'notify_disable', '0') === '1') continue;
      const bx = num(attr(c, 'xOffset', 0), 0);
      const by = num(attr(c, 'yOffset', 0), 0);
      const bw = num(attr(c, 'width', 0), 0);
      const bh = num(attr(c, 'height', 0), 0);
      if (x >= bx && x <= bx + bw && y >= by && y <= by + bh) return c;
    }
    return null;
  }

  canvas.addEventListener('pointerdown', (e) => {
    if (!model) return;
    const page = currentViewPage();
    if (!page) return;
    const rect = canvas.getBoundingClientRect();
    const x = (e.clientX - rect.left) * canvas.width / rect.width;
    const y = (e.clientY - rect.top) * canvas.height / rect.height;
    const c = hitControl(page, x, y);
    if (!c) return;
    e.preventDefault();
    clickControl(page.id, c.id, c.name);
  });

  canvas.addEventListener('pointermove', (e) => {
    if (!model) return;
    const page = currentViewPage();
    if (!page) return;
    const rect = canvas.getBoundingClientRect();
    const x = (e.clientX - rect.left) * canvas.width / rect.width;
    const y = (e.clientY - rect.top) * canvas.height / rect.height;
    const c = hitControl(page, x, y);
    canvas.title = c ? (c.name + '  id=' + c.id + '  style=' + c.style) : '';
    canvas.style.cursor = c ? 'pointer' : 'crosshair';
  });

  async function loadModel() {
    const m = await api('/api/model');
    if (m && m.pages) {
      model = m;
      lastModelVersion = m.modelVersion;
      pageStateCache.clear();
      selectedPage = Math.min(selectedPage || 0, model.pages.length - 1);
      renderPageList();
      toast('模型已载入：' + m.pages.length + ' 页 / ' + m.pages.reduce((n, p) => n + p.controls.length, 0) + ' 控件');
    }
  }

  async function pollState() {
    try {
      const s = await api('/api/state');
      if (!s || s.version == null) return;
      const prev = state;
      const changed = !prev || prev.version !== s.version || prev.page !== s.page || prev.prevPage !== s.prevPage;
      state = s;
      lastStateVersion = s.version;
      if (s.modelVersion && s.modelVersion !== lastModelVersion) {
        await loadModel();
      }
      if (follow) selectedPage = s.page;
      $('dot').className = 'dot ' + (s.connected ? (s.handshake ? 'on' : 'warn') : 'off');
      $('connText').textContent = s.connected ? (s.handshake ? '屏幕在线' : '等待握手') : '未连接';
      $('portText').textContent = s.port || '--';
      $('hsText').textContent = s.handshake ? '已握手' : '握手等待';
      $('serialBadge').textContent = s.connected ? (s.handshake ? 'ONLINE' : 'WAIT') : 'OFF';
      $('serialBadge').className = 'badge ' + (s.connected ? (s.handshake ? 'on' : 'warn') : '');
      $('serialError').textContent = s.error || '';
      if (s.error) $('serialError').classList.remove('muted');
      else $('serialError').classList.add('muted');
      if (s.frozen) {
        $('freezeBtn').textContent = '解冻画面';
        $('freezeBtn').classList.add('danger');
      } else {
        $('freezeBtn').textContent = '冻结画面';
        $('freezeBtn').classList.remove('danger');
      }
      if (follow) {
        // keep the page list selection in sync
        const item = $('pageList').querySelector('[data-page="' + s.page + '"]');
        if (item && !item.classList.contains('active')) {
          const all = $('pageList').querySelectorAll('.page-item.active');
          all.forEach(x => x.classList.remove('active'));
          item.classList.add('active');
        }
      }
      if (changed) scheduleRender();
    } catch (e) {
      $('dot').className = 'dot off';
      $('connText').textContent = '服务未响应';
    }
  }

  async function pollFrames() {
    try {
      const list = await api('/api/frames?tail=160');
      if (!Array.isArray(list)) return;
      const log = $('frameLog');
      const atBottom = log.scrollTop + log.clientHeight >= log.scrollHeight - 4 || log.scrollHeight < log.clientHeight;
      log.innerHTML = list.map(line => {
        let cls = '';
        if (line.indexOf(' TX ') >= 0) cls = 'tx';
        else if (line.indexOf(' RX ') >= 0) cls = 'rx';
        if (line.indexOf(' ERROR ') >= 0 || line.indexOf(' DROP ') >= 0) cls = 'er';
        return '<div class="' + cls + '">' + esc(line) + '</div>';
      }).join('');
      if (atBottom) log.scrollTop = log.scrollHeight;
    } catch (e) { /* ignore */ }
  }

  function bind() {
    $('followPage').addEventListener('change', (e) => {
      follow = e.target.checked;
      if (follow && state) selectedPage = state.page;
      render();
    });
    $('fitBtn').addEventListener('click', () => {
      $('screenWrap').scrollIntoView({ behavior: 'smooth', block: 'center' });
      render();
    });
    $('snapshotBtn').addEventListener('click', () => {
      try {
        const a = document.createElement('a');
        a.download = 'hmi-' + (currentViewPage() ? currentViewPage().name : 'page') + '-' + Date.now() + '.png';
        a.href = canvas.toDataURL('image/png');
        a.click();
        toast('截图已生成');
      } catch (e) { toast('截图失败: ' + e.message); }
    });
    $('connectBtn').addEventListener('click', async () => {
      const p = $('portInput').value.trim() || 'COM1';
      const b = $('baudInput').value.trim() || '115200';
      const r = await api('/api/connect?port=' + encodeURIComponent(p) + '&baud=' + encodeURIComponent(b), { method: 'POST' });
      toast(r.ok ? ('已连接 ' + p) : ('连接失败: ' + (r.error || 'unknown')));
      pollState();
    });
    $('disconnectBtn').addEventListener('click', async () => {
      await api('/api/disconnect', { method: 'POST' });
      toast('串口已断开');
      pollState();
    });
    $('handshakeBtn').addEventListener('click', async () => { await api('/api/handshake', { method: 'POST' }); toast('已发送握手 EE 55'); });
    $('reloadBtn').addEventListener('click', async () => { await api('/api/reload', { method: 'POST' }); await loadModel(); toast('模型已重载'); });
    $('freezeBtn').addEventListener('click', async () => {
      const v = state && state.frozen ? 0 : 1;
      await api('/api/inject?type=freeze&value=' + v, { method: 'POST' });
      toast(v ? '画面已冻结' : '画面已解冻');
      pollState();
    });
    $('dropBtn').addEventListener('click', async () => { await api('/api/inject?type=drop&count=1', { method: 'POST' }); toast('下一帧发送将丢弃'); });
    $('delayBtn').addEventListener('click', async () => { await api('/api/inject?type=delay&ms=300', { method: 'POST' }); toast('后续发送延迟 300ms（一次）'); });
    $('injectDisconnectBtn').addEventListener('click', async () => { await api('/api/inject?type=disconnect', { method: 'POST' }); toast('串口已模拟拔出'); pollState(); });
    $('clearLogBtn').addEventListener('click', () => { $('frameLog').innerHTML = ''; });
    $('ctrlFilter').addEventListener('input', () => { controlListPage = -1; if (model) render(); });
    window.addEventListener('resize', render);
    window.addEventListener('keydown', (e) => {
      if (e.key === 'Alt') {
        flashUntil = Date.now() + 400;
        render();
      }
    });
  }

  window.hmiTwin = {
    get model() { return model; },
    get state() { return state; },
    get page() { return currentViewPage(); },
    clickByName: async (name) => api('/api/click?name=' + encodeURIComponent(name), { method: 'POST' }),
    click: async (page, control) => api('/api/click?page=' + page + '&control=' + control, { method: 'POST' }),
    press: async (page, control) => api('/api/press?page=' + page + '&control=' + control, { method: 'POST' }),
    release: async (page, control) => api('/api/release?page=' + page + '&control=' + control, { method: 'POST' }),
    setPage: async (page) => api('/api/action', { method: 'POST', body: JSON.stringify({ action: 'setPage', page: page }) }),
    action: async (action, params) => api('/api/action', { method: 'POST', body: JSON.stringify(Object.assign({ action: action }, params || {})) }),
    text: (name) => {
      if (!state || !state.page) return '';
      const p = pageById(state.page);
      const c = controlByName(p, name);
      if (!c) return '';
      const s = state.controls.find(x => x.id === c.id);
      return s ? s.text : '';
    },
    assertText: (name, expected) => {
      const actual = window.hmiTwin.text(name);
      if (actual !== expected) throw new Error('assertText ' + name + ': expected "' + expected + '" got "' + actual + '"');
      return true;
    },
    screenshot: () => canvas.toDataURL('image/png'),
    wait: (ms) => new Promise(r => setTimeout(r, ms)),
    reload: async () => { await api('/api/reload', { method: 'POST' }); await loadModel(); }
  };

  async function boot() {
    bind();
    await loadModel();
    await pollState();
    frameTimer = setInterval(pollFrames, 700);
    stateTimer = setInterval(pollState, 60);
    pollFrames();
  }

  boot().catch(err => {
    console.error(err);
    const hint = $('screenHint');
    if (hint) { hint.textContent = '启动失败: ' + err.message; hint.classList.remove('hidden'); }
  });
})();
