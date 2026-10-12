'use strict';
// Keep the original master-simulation demo behavior while sharing the review layout.
(() => {
 const find = id => document.getElementById(id);
 const page = find('page-simulation');
 const selected = () => find('mode').value === '主站模拟预验收' && state.tab === '主站模拟';
 const visible = () => selected() && !page.hidden;
 const view = {mounted: false, settings: false, hidden: new Set(), columnFilters: false,
  recording: false, clock: null, cursor: 0, sequence: 0, records: []};
 const widths = [90, 260, 90, 110, 110, 200, 150];
 const workbench = document.createElement('div');
 workbench.id = 'manual-workbench';
 workbench.hidden = true;
 workbench.innerHTML = `
  <div class="mp-filters">
   <div class="mp-controls">
    <div class="mp-types" role="group" aria-label="主站模拟点位类型">${['遥信', '遥测', '遥控', '遥调'].map(type => `<button data-mp-type="${type}" aria-pressed="false">${type}</button>`).join('')}</div>
    <div id="mp-run-slot" class="mp-actions"></div>
   </div>
   <div class="mp-display-actions">
    <button id="mp-settings-toggle" aria-expanded="false" aria-controls="mp-settings">协议操作</button>
    <div id="mp-search-slot"></div><div id="mp-clear-slot"></div><div id="mp-filter-slot"></div>
   </div>
  </div>
  <section id="mp-settings" aria-label="协议操作" hidden>
   <div id="mp-protocol-slot"></div>
  </section>
  <div id="mp-table-slot"></div><span id="mp-point-total-slot" hidden></span>
  <div id="mp-column-menu" class="mp-column-menu" aria-label="显示列" hidden></div>`;
 page.append(workbench);
 const footer = find('review-base-footer');
 const footerMeta = document.createElement('span');
 footerMeta.id = 'mp-footer-meta';
 footerMeta.className = 'review-footer-meta';
 footerMeta.hidden = true;
 footerMeta.innerHTML = '<span id="mp-count-slot"></span>';
 footer.insertBefore(footerMeta, find('review-base-progress'));
 const help = document.createElement('button');
 help.id = 'mp-help'; help.textContent = '本页帮助'; help.hidden = true;
 footer.querySelector('.review-footer-actions').prepend(help);
 const moved = [];
 function relocate(element, destination) {
  const marker = document.createComment('manual-control-origin');
  element.before(marker); moved.push({element, marker}); destination.append(element);
 }
 function mount() {
  // Release the previous workbench synchronously before moving shared controls.
  document.dispatchEvent(new Event('prototype-release-simulation-controls'));
  relocate(find('simulation-counts'), find('mp-count-slot'));
  relocate(find('review-base-progress'), footerMeta);
  ['run', 'stop-run'].forEach(id => relocate(find(id), find('mp-run-slot')));
  relocate(find('point-search'), find('mp-search-slot'));
  relocate(find('reset-run'), find('mp-clear-slot'));
  relocate(find('point-filter-menu'), find('mp-filter-slot'));
  relocate(find('debug-actions'), find('mp-protocol-slot'));
  relocate(document.querySelector('.simulation-table'), find('mp-table-slot'));
  relocate(find('point-total'), find('mp-point-total-slot'));
  if (Object.values(sim.filters).some(Boolean)) view.columnFilters = true;
  view.mounted = true;
 }
 function unmount() {
  moved.forEach(({element, marker}) => marker.replaceWith(element)); moved.length = 0;
  view.mounted = false;
  if (!selected()) { view.records = []; view.cursor = 0; view.sequence = 0; }
  const wrap = document.querySelector('.simulation-table'), table = wrap.querySelector('table');
  wrap.style.maxHeight = '';
  table.querySelector('colgroup')?.remove();
  table.removeAttribute('aria-label'); table.style.width = '';
  find('run').removeAttribute('title'); find('stop-run').removeAttribute('title');
  find('simulation-counts').removeAttribute('aria-label');
  find('simulation-counts').removeAttribute('title');
  footer.querySelector('[data-go="report"]').disabled = false;
  table.querySelectorAll('.mp-hidden-col,.mp-fixed').forEach(cell => {
   cell.classList.remove('mp-hidden-col', 'mp-fixed', 'mp-fixed-0', 'mp-fixed-1', 'mp-fixed-2');
  });
  syncRunButtons();
 }
 function resizeTable() {
  if (!visible() || !view.mounted) return;
  const wrap = document.querySelector('.simulation-table'), main = page.parentElement;
  const bottom = Math.min(main.getBoundingClientRect().bottom - parseFloat(getComputedStyle(main).paddingBottom),
   document.querySelector('.statusbar').getBoundingClientRect().top - 16);
  wrap.style.maxHeight = Math.max(120, bottom - wrap.getBoundingClientRect().top) + 'px';
 }
 function arrangeColumns() {
  if (!view.mounted || !selected()) return;
  const wrap = document.querySelector('.simulation-table'), table = wrap.querySelector('table');
  table.setAttribute('aria-label', '主站模拟点表');
  let group = table.querySelector('colgroup');
  if (!group) { group = document.createElement('colgroup'); table.prepend(group); }
  const shown = widths.map((_, index) => index).filter(index => !view.hidden.has(index));
  const minimum = shown.reduce((total, index) => total + widths[index], 0);
  const extra = Math.max(0, wrap.clientWidth - minimum), last = shown[shown.length - 1];
  group.innerHTML = '<col class="mp-hidden-col">' + widths.map((width, index) => `<col style="width:${width + (index === last ? extra : 0)}px" ${view.hidden.has(index) ? 'class="mp-hidden-col"' : ''}>`).join('');
  table.style.minWidth = minimum + 'px'; table.style.width = (minimum + extra) + 'px';
  table.querySelectorAll('tr').forEach(row => [...row.children].forEach((cell, index) => {
   const regular = row.children.length > 1;
   cell.classList.toggle('mp-hidden-col', regular && (index === 0 || view.hidden.has(index - 1)));
   cell.classList.toggle('mp-fixed', regular && index < 3);
   for (let fixed = 0; fixed < 3; fixed++) cell.classList.toggle('mp-fixed-' + fixed, regular && index === fixed);
  }));
  find('point-head').querySelectorAll('tr:first-child th').forEach(cell => { cell.title = '右键选择显示列'; cell.tabIndex = 0; });
  workbench.classList.toggle('mp-column-filters-visible', view.columnFilters);
  resizeTable();
 }
 function refreshControls() {
  if (!view.mounted || !selected()) return;
  workbench.querySelectorAll('[data-mp-type]').forEach(button => {
   const current = button.dataset.mpType === find('point-type').value;
   button.classList.toggle('selected', current); button.setAttribute('aria-pressed', String(current));
   button.disabled = false;
  });
  find('run').textContent = '▷ 开始';
  find('run').title = '开始记录本次 104 接收样本';
  find('run').disabled = view.recording || !state.connected;
  find('stop-run').textContent = '□ 结束';
  find('stop-run').title = '结束记录并保留本次报告';
  find('stop-run').disabled = !view.recording;
  find('reset-run').disabled = view.recording;
  find('mp-settings').hidden = !view.settings;
  find('mp-settings-toggle').setAttribute('aria-expanded', String(view.settings));
  footer.querySelector('[data-go="report"]').disabled = view.recording || !report.task?.samples?.length;
  const type = find('point-type').value;
  const received = state.results.filter(row => row.type === type).length;
  const samples = view.records.filter(row => row.type === type).length;
  find('simulation-counts').innerHTML = `<span>${type}已收到点数 <b>${received}/${pointNames.length}</b></span><span>点值接收 <b>${samples}</b> 次</span>`;
  find('simulation-counts').setAttribute('aria-label', `当前${type}接收统计`);
  find('simulation-counts').title = '当前类型的收到点数按类型和 IOA 去重，点值接收次数逐条累计；收到数据不代表人工验收通过。';
  arrangeColumns();
 }
 function closeMenus() { find('mp-column-menu').hidden = true; find('point-filter-menu').open = false; }
 function refreshVisibility() {
  const shown = visible();
  workbench.hidden = !shown; footerMeta.hidden = !shown; help.hidden = !shown;
  document.body.classList.toggle('manual-workbench-active', shown);
  if (shown && !view.mounted) { mount(); renderPointHeader(); renderPoints(); }
  else if (!shown && view.mounted) { unmount(); renderPointHeader(); renderPoints(); }
  if (!shown) closeMenus();
  if (shown) refreshControls();
 }
 find('mp-settings-toggle').onclick = () => { view.settings = !view.settings; refreshControls(); };
 workbench.querySelector('.mp-types').onclick = event => {
  const button = event.target.closest('[data-mp-type]');
  if (!button || button.dataset.mpType === find('point-type').value) return;
  find('point-type').value = button.dataset.mpType;
  find('point-type').dispatchEvent(new Event('change', {bubbles: true}));
 };
 help.onclick = () => modal('主站模拟使用说明', '<p>104 连接由“通道建立”管理；“开始”和“结束”界定本次接收记录与报告的范围，不主动逐点发测试值，也不暂停记录。</p><p>记录期间可切换点位类型、搜索或筛选异常。总召、时钟同步、测试帧和链路复位在“协议操作”中。</p><p>收到样本不等于人工验收通过。本页使用演示来报，不连接真实设备。</p>');
 function recordSample() {
  if (!view.recording || !state.connected) return;
  const cursor = view.cursor++, index = Math.floor(cursor / 2) % pointNames.length;
  const type = cursor % 2 ? '遥测' : '遥信';
  const sequence = ++view.sequence;
  const value = ['遥信', '遥控'].includes(type) ? (sequence % 2 ? '合' : '分') : (120 + index + sequence % 10 / 10).toFixed(2);
  const abnormal = index === 10;
  const row = {ioa: index + 1, name: pointName(index, type), type, value, actual: value,
   quality: abnormal ? '无效' : '正常', status: abnormal ? '异常' : '已接收',
   reason: abnormal ? '品质无效（演示）' : '—', time: new Date().toLocaleTimeString('zh-CN')};
  view.records.push(row);
  const previous = state.results.findIndex(item => item.type === type && item.ioa === row.ioa);
  if (previous < 0) state.results.push(row); else state.results[previous] = row;
  report.task.samples = view.records;
  report.task.points = state.results.map(item => ({...item}));
  find('run-progress').textContent = `记录中 · 已接收 ${view.records.length} 条样本`;
  renderPoints(); renderReport();
 }
 function beginRecording(event) {
  if (!selected()) return;
  event.preventDefault(); event.stopImmediatePropagation();
  if (view.recording || !state.connected) return;
  state.results = []; view.records = []; view.cursor = 0; view.sequence = 0;
  view.recording = true; state.running = true; sim.paused = false;
  report.task = {mode: '主站模拟', recordingOnly: true, channel: state.active + 1,
   started: new Date().toLocaleString('sv-SE'), total: pointNames.length * 4, status: '记录中', samples: [], points: []};
  report.filter = 'all';
  find('run-progress').textContent = '记录中 · 等待 104 来报';
  log('主站模拟开始记录接收样本');
  renderPoints(); renderReport(); syncRunButtons();
  // Browser-only incoming samples continue until the user ends this recording batch.
  view.clock = setInterval(recordSample, 1000);
 }
 function endRecording(status = '已结束') {
  if (!view.recording) return;
  clearInterval(view.clock); view.clock = null;
  view.recording = false; state.running = false; sim.paused = false;
  report.task.status = status;
  find('run-progress').textContent = `${status} · 本次记录 ${view.records.length} 条样本`;
  log('主站模拟结束记录'); renderPoints(); renderReport(); syncRunButtons();
 }
 find('run').addEventListener('click', beginRecording, true);
 find('stop-run').addEventListener('click', event => {
  if (!selected()) return;
  event.preventDefault(); event.stopImmediatePropagation(); endRecording();
 }, true);
 find('point-type').addEventListener('change', event => {
  if (!selected()) return;
  event.stopImmediatePropagation(); sim.filters = {}; sim.onlyExceptions = false;
  renderPointHeader(); renderPoints(); renderReport();
 }, true);
 find('reset-run').addEventListener('click', event => {
  if (!selected()) return;
  event.preventDefault(); event.stopImmediatePropagation();
  if (view.recording) return;
  state.results = []; sim.onlyExceptions = false; view.records = [];
  find('run-progress').textContent = '就绪 · 显示已清空'; renderPoints();
 }, true);
 function openColumns(event) {
  if (!visible() || !view.mounted) return;
  event.preventDefault();
  const menu = find('mp-column-menu');
  menu.innerHTML = '<span class="mp-column-title">显示列</span>' + pointColumns().map((name, index) => `<label><input type="checkbox" data-mp-column="${index}" ${view.hidden.has(index) ? '' : 'checked'} ${index < 2 ? 'disabled' : ''}>${escapeHtml(name)}</label>`).join('') + `<hr><label><input id="mp-show-column-filters" type="checkbox" ${view.columnFilters ? 'checked' : ''}>显示列筛选</label>`;
  menu.hidden = false;
  menu.style.left = Math.max(8, Math.min(event.clientX || event.target.getBoundingClientRect().left, innerWidth - 235)) + 'px';
  menu.style.top = Math.max(8, Math.min(event.clientY || event.target.getBoundingClientRect().bottom, innerHeight - menu.offsetHeight - 8)) + 'px';
 }
 find('point-head').addEventListener('contextmenu', openColumns);
 find('point-head').addEventListener('keydown', event => { if (event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')) openColumns(event); });
 find('mp-column-menu').onchange = event => {
  if (event.target.hasAttribute('data-mp-column')) {
   const column = Number(event.target.dataset.mpColumn);
   event.target.checked ? view.hidden.delete(column) : view.hidden.add(column);
  } else if (event.target.id === 'mp-show-column-filters') {
   view.columnFilters = event.target.checked;
   if (!view.columnFilters) { sim.filters = {}; renderPointHeader(); renderPoints(); }
  }
  arrangeColumns();
 };
 document.addEventListener('click', event => { if (!find('mp-column-menu').contains(event.target)) find('mp-column-menu').hidden = true; });
 document.addEventListener('keydown', event => { if (event.key === 'Escape' && visible()) closeMenus(); });
 document.addEventListener('prototype-release-simulation-controls', () => { if (view.mounted && !selected()) unmount(); });
 document.addEventListener('prototype-navigation', refreshVisibility);
 ['prototype-points-render', 'prototype-task-change', 'prototype-connection-change'].forEach(name => document.addEventListener(name, refreshControls));
 document.addEventListener('prototype-connection-change', () => { if (selected() && view.recording && !state.connected) endRecording('连接中断'); });
 find('mode').addEventListener('change', () => queueMicrotask(refreshVisibility));
 find('simulation-tabs').addEventListener('click', () => queueMicrotask(refreshVisibility));
 addEventListener('resize', arrangeColumns);
 addEventListener('pagehide', () => clearInterval(view.clock));
 refreshVisibility();
})();
