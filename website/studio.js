'use strict';

(() => {
  // Palette values mirror RenderStyle::fromSettings in the native client.
  const palettes = {
    light: { name: '素笺', panel: '#ffffff', ink: '#1c2026', accent: '#262a31', selectedInk: '#ffffff', muted: '#6a727e', border: '#dde1e6', canvas: '#f6f7f9', paper: '#ffffff', highlight: '#e5e5e6', highlightInk: '#24282e', indexAlpha: 0.72 },
    paper: { name: '宣纸', panel: '#fffcf0', ink: '#100f0f', accent: '#af3029', selectedInk: '#fffcf0', muted: '#6f6e69', border: '#dad8ce', canvas: '#f2f0e5', paper: '#fffcf0', highlight: '#f7e8dc', highlightInk: '#872823', indexAlpha: 0.771 },
    jade: { name: '青瓷', panel: '#fafcfb', ink: '#14211b', accent: '#1e6b53', selectedInk: '#ffffff', muted: '#5a6d63', border: '#cfdcd5', canvas: '#eef2ef', paper: '#fafcfb', highlight: '#e4eeea', highlightInk: '#1c5845', indexAlpha: 0.8102 },
    dark: { name: '松烟', panel: '#1e1f23', ink: '#ecebe7', accent: '#44474f', selectedInk: '#ffffff', muted: '#93918b', border: '#34363c', canvas: '#18191c', paper: '#202125', dark: true, highlight: '#37373b', highlightInk: '#ecebe7', indexAlpha: 0.72 }
  };
  // These are the same appearance examples as candidates_page.cpp, not query results.
  const samples = {
    single: { preedit: 'ni', words: ['你', '尼', '呢', '泥', '拟', '逆', '妮', '倪', '腻'] },
    double: { preedit: 'nihao', words: ['你好', '你号', '拟好', '拟合', '霓虹', '倪皓', '逆号', '泥壕', '妮好'] },
    mixed: { preedit: 'nihao', words: ['你好', '你号', '拟好', '你好啊', '你好呀', '你好吗', '你还好', '你好吧', '你好哇'] }
  };
  const shapeLabels = { rounded: '圆润', square: '方正', capsule: '胶囊' };
  const spacingLabels = { compact: '紧凑', standard: '标准', spacious: '宽松' };
  const defaults = { theme: 'light', shape: 'rounded', spacing: 'standard', fontSize: 20, pageSize: 9 };
  const storageKey = 'modernime-appearance-v1';
  const root = document.querySelector('#appearance-studio');
  const list = document.querySelector('#studio-candidates');
  const panel = document.querySelector('#studio-candidate-panel');
  const writing = document.querySelector('#studio-writing');
  const hint = document.querySelector('#studio-hint');
  let state = { ...defaults };
  try {
    const saved = JSON.parse(localStorage.getItem(storageKey));
    if (saved) {
      const legacy = { 'classic-blue': 'light', blue: 'light', amber: 'paper', rose: 'paper', night: 'dark', lavender: 'dark', dusk: 'dark', midnight: 'dark', 'high-contrast': 'dark' };
      const theme = Object.hasOwn(legacy, saved.theme) ? legacy[saved.theme] : saved.theme;
      if (Object.hasOwn(palettes, theme)) state.theme = theme;
      if (Object.hasOwn(shapeLabels, saved.shape)) state.shape = saved.shape;
      if (Object.hasOwn(spacingLabels, saved.spacing)) state.spacing = saved.spacing;
      if (Number.isInteger(saved.fontSize) && saved.fontSize >= 14 && saved.fontSize <= 28) state.fontSize = saved.fontSize;
      if (Number.isInteger(saved.pageSize) && saved.pageSize >= 3 && saved.pageSize <= 9) state.pageSize = saved.pageSize;
    }
  } catch { /* Browser storage is optional; the live controls still work. */ }
  let sample = 'double';
  let pages = [];
  let pageIndex = 0;
  let cursor = 0;
  let layoutFrame;
  let pageMotion = 0;

  // Each theme has an original motif, drawn with its actual panel and accent colors.
  const paletteArt = {
    jade: `<path d="M29 35L34 5M29 24L40 15M31 16L22 11" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round"/>
      <path d="M32 25C36 11 45 9 51 10C47 20 41 25 32 25Z" fill="currentColor" opacity=".8"/>
      <path d="M32 18C22 18 17 13 15 7C23 7 29 10 32 18Z" fill="currentColor" opacity=".45"/>
      <path d="M29 31C18 32 13 28 11 23C20 21 26 24 29 31Z" fill="currentColor" opacity=".3"/>
      <path d="M30 18H34M28 29H32" stroke="var(--swatch-panel)" stroke-width="2"/>`,
    paper: `<circle cx="39" cy="14" r="8" fill="currentColor" opacity=".85"/>
      <path d="M0 28Q17 17 35 27T64 24V40H0Z" fill="currentColor" opacity=".2"/>
      <path d="M0 36Q21 24 41 32T64 29V40H0Z" fill="currentColor" opacity=".4"/>
      <path d="M8 12H18M12 16H22" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" opacity=".35"/>`,
    light: `<circle cx="32" cy="20" r="9" fill="currentColor" opacity=".08"/>
      <circle cx="32" cy="20" r="6" fill="none" stroke="currentColor" stroke-width="1.5"/>
      <path d="M32 5V9M32 31V35M17 20H21M43 20H47M21 9L24 12M40 28L43 31M21 31L24 28M40 12L43 9" stroke="currentColor" stroke-width="1.5" stroke-linecap="round"/>
      <path d="M7 35H20M44 35H57" stroke="currentColor" stroke-width="1.2" opacity=".2"/>`,
    dark: `<circle cx="32" cy="20" r="9" fill="currentColor" opacity=".12"/>
      <circle cx="32" cy="20" r="6" fill="currentColor" opacity=".8"/>
      <ellipse cx="32" cy="20" rx="23" ry="8" transform="rotate(-25 32 20)" fill="none" stroke="currentColor" stroke-width="1.2" opacity=".6"/>
      <circle cx="13" cy="29" r="2" fill="currentColor"/><path d="M48 6V10M46 8H50M15 9V12M13.5 10.5H16.5" stroke="currentColor" stroke-width="1.2" stroke-linecap="round"/>`
  };

  const paletteContainer = document.querySelector('#studio-palettes');
  Object.entries(palettes).forEach(([key, palette]) => {
    const button = document.createElement('button');
    button.type = 'button';
    button.dataset.palette = key;
    button.setAttribute('aria-label', palette.name);
    const swatch = document.createElement('span');
    swatch.className = 'palette-sample';
    swatch.style.cssText = `--swatch-panel:${palette.panel};background:${palette.panel};color:${palette.accent};border-color:${palette.border}`;
    swatch.innerHTML = `<svg viewBox="0 0 64 40" xmlns="http://www.w3.org/2000/svg" focusable="false">${paletteArt[key]}</svg>`;
    swatch.setAttribute('aria-hidden', 'true');
    const label = document.createElement('span');
    label.textContent = palette.name;
    button.append(swatch, label);
    button.addEventListener('click', () => update({ theme: key }));
    paletteContainer.append(button);
  });

  function settingsSnippet() {
    return `# ModernIME 候选外观配置片段\n# 仅合并以下键到现有 settings.conf，勿覆盖整个文件。\nappearance.sync_candidate_theme=false\ncandidate.theme=${state.theme}\ncandidate.shape=${state.shape}\ncandidate.font_size=${state.fontSize}\ncandidate.spacing=${state.spacing}\ncandidate.page_size=${state.pageSize}\n`;
  }

  function update(change = {}, persist = true) {
    const changedTheme = change.theme && change.theme !== state.theme;
    const themeSnapshot = changedTheme && persist ? window.siteMotion?.captureTheme() : null;
    state = { ...state, ...change };
    const palette = palettes[state.theme];
    root.dataset.theme = state.theme;
    const properties = {
      panel: palette.panel, ink: palette.ink, accent: palette.accent,
      'selected-ink': palette.selectedInk, muted: palette.muted,
      highlight: palette.highlight, 'highlight-ink': palette.highlightInk, 'index-alpha': palette.indexAlpha,
      border: palette.border, canvas: palette.canvas, paper: palette.paper,
      'control-accent': palette.dark ? '#44474f' : palette.accent,
      'font-size': `${state.fontSize}pt`,
      'number-size': `${Math.max(10, state.fontSize - 4)}px`,
      'preedit-size': `${Math.max(12, state.fontSize - 2)}px`,
      'panel-radius': { rounded: '12px', square: '4px', capsule: '999px' }[state.shape],
      'selected-radius': { rounded: '7px', square: '2px', capsule: '999px' }[state.shape],
      gap: { compact: '4px', standard: '8px', spacious: '14px' }[state.spacing],
      padding: { compact: '5px', standard: '8px', spacious: '12px' }[state.spacing],
      'candidate-width': `${state.pageSize * (state.fontSize * 1.53 + 28) + 20}px`
    };
    Object.entries(properties).forEach(([name, value]) => root.style.setProperty('--studio-' + name, value));
    document.documentElement.style.setProperty('--try-accent', palette.accent);
    document.documentElement.style.setProperty('--try-ink', palette.selectedInk);
    document.querySelectorAll('[data-palette]').forEach(button => button.setAttribute('aria-pressed', String(button.dataset.palette === state.theme)));
    document.querySelectorAll('[data-shape]').forEach(button => button.setAttribute('aria-pressed', String(button.dataset.shape === state.shape)));
    document.querySelectorAll('[data-spacing]').forEach(button => button.setAttribute('aria-pressed', String(button.dataset.spacing === state.spacing)));
    document.querySelector('#studio-font-size').value = state.fontSize;
    document.querySelector('#studio-font-value').value = state.fontSize + ' pt';
    document.querySelector('#studio-width').value = state.pageSize;
    document.querySelector('#studio-width-value').value = state.pageSize + ' 个单字';
    document.querySelector('#studio-current-theme').textContent = palette.name;
    document.querySelector('#studio-selection-summary').textContent = `${palette.name}，${shapeLabels[state.shape]}轮廓，${state.fontSize} pt，${spacingLabels[state.spacing]}间距，${state.pageSize} 个单字栏宽。`;
    document.querySelector('#studio-config').textContent = settingsSnippet();
    if (persist) {
      try { localStorage.setItem(storageKey, JSON.stringify(state)); } catch { /* No text content is persisted. */ }
    }
    pageIndex = 0;
    cursor = 0;
    scheduleLayout();
    if (changedTheme && persist) window.siteMotion?.theme(themeSnapshot, document.querySelector(`[data-palette="${state.theme}"]`));
  }

  function createCandidate(word, index) {
    const button = document.createElement('button');
    button.type = 'button';
    const number = document.createElement('small');
    number.textContent = index + 1;
    number.setAttribute('aria-hidden', 'true');
    const text = document.createElement('span');
    text.textContent = word;
    button.append(number, text);
    button.setAttribute('aria-label', `候选 ${index + 1}：${word}`);
    return button;
  }

  function scheduleLayout(direction = 0) {
    if (direction) pageMotion = direction;
    cancelAnimationFrame(layoutFrame);
    layoutFrame = requestAnimationFrame(measurePages);
  }

  function measurePages() {
    const words = samples[sample].words;
    document.querySelector('#studio-preedit').textContent = samples[sample].preedit;
    const measuring = document.createElement('div');
    measuring.className = 'studio-candidate-list studio-measure';
    measuring.setAttribute('aria-hidden', 'true');
    words.forEach((word, index) => measuring.append(createCandidate(word, index)));
    root.append(measuring);
    const widths = [...measuring.children].map(button => button.getBoundingClientRect().width);
    const gap = parseFloat(getComputedStyle(list).gap) || 0;
    const available = list.clientWidth;
    measuring.remove();
    pages = [];
    let current = [], used = 0;
    words.forEach((word, index) => {
      const required = widths[index] + (current.length ? gap : 0);
      if (current.length && (used + required > available || current.length === state.pageSize)) {
        pages.push(current);
        current = [];
        used = 0;
      }
      used += widths[index] + (current.length ? gap : 0);
      current.push(word);
    });
    if (current.length) pages.push(current);
    pageIndex = Math.min(pageIndex, pages.length - 1);
    cursor = 0;
    renderPage(pageMotion);
    pageMotion = 0;
  }

  function paintSelection() {
    [...list.children].forEach((button, index) => {
      button.classList.toggle('is-selected', cursor === index);
      button.setAttribute('aria-pressed', String(cursor === index));
      button.tabIndex = cursor === index ? 0 : -1;
    });
  }

  function commit(index) {
    const word = pages[pageIndex]?.[index];
    if (!word) return;
    if (writing.value.length - (writing.selectionEnd - writing.selectionStart) + word.length > writing.maxLength) {
      hint.textContent = '试写区已满，可以先删掉一些文字。';
      return;
    }
    cursor = index;
    paintSelection();
    writing.setRangeText(word, writing.selectionStart, writing.selectionEnd, 'end');
    writing.focus({ preventScroll: true });
    window.siteMotion?.commit(list.children[index], writing, word);
    hint.textContent = `已插入「${word}」。也可以直接在上面输入。`;
  }

  function renderPage(direction = 0) {
    list.replaceChildren();
    (pages[pageIndex] || []).forEach((word, index) => {
      const button = createCandidate(word, index);
      button.addEventListener('click', () => commit(index));
      button.addEventListener('focus', () => { cursor = index; paintSelection(); });
      list.append(button);
    });
    cursor = Math.min(cursor, list.children.length - 1);
    paintSelection();
    document.querySelector('#studio-page-info').textContent = `第 ${pageIndex + 1} / ${pages.length} 页`;
    document.querySelector('#studio-prev').disabled = pageIndex <= 0;
    document.querySelector('#studio-next').disabled = pageIndex >= pages.length - 1;
    if (direction) window.siteMotion?.candidates(list, direction);
  }

  function turnPage(offset) {
    const next = pageIndex + offset;
    if (next < 0 || next >= pages.length) return;
    pageIndex = next;
    cursor = 0;
    renderPage(offset);
  }

  document.querySelectorAll('[data-shape]').forEach(button => button.addEventListener('click', () => update({ shape: button.dataset.shape })));
  document.querySelectorAll('[data-spacing]').forEach(button => button.addEventListener('click', () => update({ spacing: button.dataset.spacing })));
  document.querySelector('#studio-font-size').addEventListener('input', event => update({ fontSize: Number(event.target.value) }));
  document.querySelector('#studio-width').addEventListener('input', event => update({ pageSize: Number(event.target.value) }));
  document.querySelectorAll('[data-sample]').forEach(button => button.addEventListener('click', () => {
    sample = button.dataset.sample;
    document.querySelectorAll('[data-sample]').forEach(item => item.setAttribute('aria-pressed', String(item === button)));
    pageIndex = 0;
    cursor = 0;
    scheduleLayout(1);
  }));
  document.querySelector('#studio-reset').addEventListener('click', () => {
    update({ ...defaults });
    hint.textContent = '已恢复默认的素笺外观，试写文字保留。';
  });
  document.querySelector('#clear-writing').addEventListener('click', () => {
    writing.value = '';
    writing.focus({ preventScroll: true });
    hint.textContent = '试写区已清空。';
  });
  document.querySelector('#studio-prev').addEventListener('click', () => turnPage(-1));
  document.querySelector('#studio-next').addEventListener('click', () => turnPage(1));
  panel.addEventListener('keydown', event => {
    if (event.isComposing || event.ctrlKey || event.metaKey || event.altKey) return;
    const count = pages[pageIndex]?.length || 0;
    if (!count) return;
    if (event.key === 'ArrowRight' || event.key === 'ArrowLeft') {
      event.preventDefault();
      cursor = (cursor + (event.key === 'ArrowRight' ? 1 : count - 1)) % count;
      paintSelection();
      list.children[cursor].focus();
    } else if (event.key === 'PageDown' || event.key === 'PageUp') {
      event.preventDefault();
      turnPage(event.key === 'PageDown' ? 1 : -1);
      panel.focus();
    } else if (event.key === ' ' || event.key === 'Enter' || /^[1-9]$/.test(event.key)) {
      event.preventDefault();
      commit(/^[1-9]$/.test(event.key) ? Number(event.key) - 1 : cursor);
    }
  });
  document.querySelector('#copy-appearance').addEventListener('click', async () => {
    if (await copyText(settingsSnippet())) {
      notify('已复制外观配置片段，请合并到现有配置中。');
    } else {
      const range = document.createRange();
      range.selectNodeContents(document.querySelector('#studio-config'));
      const selection = window.getSelection();
      selection.removeAllRanges();
      selection.addRange(range);
      notify('已选中配置，请按 Ctrl+C 复制。');
    }
  });
  document.querySelector('#download-appearance').addEventListener('click', () => {
    const blob = new Blob([settingsSnippet()], { type: 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const anchor = document.createElement('a');
    anchor.href = url;
    anchor.download = `ModernIME-${palettes[state.theme].name}-外观.conf`;
    document.body.append(anchor);
    anchor.click();
    anchor.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
    notify('外观配置片段已准备下载。');
  });
  document.querySelector('.studio-controls').addEventListener('submit', event => event.preventDefault());
  let lastWidth = 0;
  const observer = new ResizeObserver(entries => {
    const width = entries[0].contentRect.width;
    if (Math.abs(lastWidth - width) > .5) { lastWidth = width; scheduleLayout(); }
  });
  observer.observe(panel);
  document.fonts.ready.then(() => scheduleLayout());
  update({}, false);
})();
