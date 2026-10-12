'use strict';
// Reuse the station demo's controls and execution state in the master workbench layout.
(() => {
 const find = id => document.getElementById(id);
 const page = find('page-simulation');
 const modeName = '站内远动校核';
 const selected = () => find('mode').value === modeName && state.tab === modeName;
 const visible = () => selected() && !page.hidden;
 const view = {follow: true, settings: false, hidden: new Set([7, 8]), mounted: false, lastPoint: null};
 const widths = [90, 220, 90, 90, 110, 95, 230, 280, 280];
 const workbench = document.createElement('div');
 workbench.id = 'station-workbench';
 workbench.hidden = true;
 workbench.innerHTML = `
  <div class="sr-toolbar"><div id="sr-count-slot"></div><div class="sr-actions">
   <label class="sr-follow"><input id="sr-follow" type="checkbox" role="switch" checked><span class="sr-switch" aria-hidden="true"></span><span>跟随执行</span></label>
   <span class="sr-separator" aria-hidden="true"></span><div id="sr-run-slot" class="sr-actions"></div>
   <span class="sr-separator sr-service-separator" aria-hidden="true"></span>
   <span class="sr-connections"><span id="sr-104" class="sr-connection" role="status"></span><span class="sr-connection-divider" aria-hidden="true"></span><span id="sr-61850" class="sr-connection" role="status"></span></span>
  </div></div>
  <div class="sr-filters">
   <div class="sr-types" role="group" aria-label="校核点位类型">${['遥信', '遥测'].map((type, i) => `<button data-sr-type="${type}" aria-pressed="${i === 0}" class="${i === 0 ? 'selected' : ''}">${type}</button>`).join('')}</div>
   <div id="sr-search-slot"></div>
   <div class="sr-filter-actions">
    <button id="sr-settings-toggle" aria-expanded="false" aria-controls="sr-settings">校核设置</button><div id="sr-clear-slot"></div></div>
  </div>
  <section id="sr-settings" aria-label="校核设置" hidden><div class="sr-settings-grid simulation-fields" id="sr-settings-grid"></div><p id="sr-selection-summary"></p></section>
  <div id="sr-table-slot"></div>
  <div class="sr-table-meta"><span id="sr-point-total-slot"></span><span id="sr-filter-summary"></span></div>
  <div id="sr-column-menu" class="sr-column-menu" aria-label="显示列" hidden></div>`;
 page.append(workbench);
 const footer = document.createElement('span');
 footer.id = 'station-footer-actions';
 footer.hidden = true;
 footer.innerHTML = '<button id="sr-backend">后台验证</button><button id="sr-help">本页帮助</button><button id="sr-report" disabled>查看执行报告</button>';
 document.querySelector('.statusbar').append(footer);

 // Mark original positions so other modes retain their existing workbench.
 const moved = [];
 function relocate(element, destination) {
  const marker = document.createComment('station-control-origin');
  element.before(marker); moved.push({element, marker}); destination.append(element);
 }
 function mount() {
  relocate(find('simulation-counts'), find('sr-count-slot'));
  ['run', 'pause-run', 'stop-run'].forEach(id => relocate(find(id), find('sr-run-slot')));
  relocate(find('point-search'), find('sr-search-slot'));
  relocate(find('reset-run'), find('sr-clear-slot'));
  ['scope-field', 'test-value-field', 'interval-field'].forEach(id => relocate(find(id), find('sr-settings-grid')));
  relocate(document.querySelector('.simulation-table'), find('sr-table-slot'));
  relocate(find('point-total'), find('sr-point-total-slot'));
  find('point-search').placeholder = '搜索 RCD 点名或 Reference';
  view.mounted = true;
 }
 function unmount() {
  moved.forEach(({element, marker}) => { marker.replaceWith(element); }); moved.length = 0;
  view.mounted = false;
  find('point-search').placeholder = pointSearchPlaceholder();
  find('pause-run').textContent = 'Ⅱ 暂停';
  find('stop-run').textContent = '□ 停止';
  find('reset-run').disabled = false;
  document.querySelector('.simulation-table').style.maxHeight = '';
  document.querySelector('.simulation-table table colgroup')?.remove();
  document.querySelector('.simulation-table table').removeAttribute('aria-label');
  syncRunButtons();
 }
 function resizeTable() {
  if (!visible()) return;
  const wrap = document.querySelector('.simulation-table');
  const main = page.parentElement;
  const bottom = Math.min(main.getBoundingClientRect().bottom - parseFloat(getComputedStyle(main).paddingBottom),
   document.querySelector('.statusbar').getBoundingClientRect().top - 16);
  wrap.style.maxHeight = Math.max(120, bottom - wrap.getBoundingClientRect().top - 30) + 'px';
 }
 function arrangeColumns() {
  if (!view.mounted) return;
  const table = document.querySelector('.simulation-table table');
  const columns = pointColumns();
  table.setAttribute('aria-label', '站内远动校核点表');
  let group = table.querySelector('colgroup');
  if (!group) { group = document.createElement('colgroup'); table.prepend(group); }
  group.innerHTML = '<col style="width:40px">' + columns.map((_, i) => `<col style="width:${widths[i]}px" ${view.hidden.has(i) ? 'class="sr-hidden-col"' : ''}>`).join('');
  table.style.minWidth = (40 + widths.reduce((sum, width, i) => sum + (view.hidden.has(i) ? 0 : width), 0)) + 'px';
  table.querySelectorAll('tr').forEach(row => [...row.children].forEach((cell, i) => {
   cell.classList.toggle('sr-hidden-col', i > 0 && view.hidden.has(i - 1));
   cell.classList.toggle('sr-fixed', i < 3 && row.children.length > 1);
   for (let fixed = 0; fixed < 3; fixed++) cell.classList.toggle('sr-fixed-' + fixed, i === fixed && row.children.length > 1);
   cell.style.width = i === 0 ? '40px' : widths[i - 1] + 'px';
   if (cell.tagName === 'TH' && i > 0) { cell.dataset.srColumn = i - 1; cell.tabIndex = 0; cell.title = '右键选择显示列'; }
  }));
  const frozenCells = [...find('point-head').rows[0].cells].slice(0, 3);
  const offsets = [0, frozenCells[0].getBoundingClientRect().width,
   frozenCells[0].getBoundingClientRect().width + frozenCells[1].getBoundingClientRect().width];
  table.querySelectorAll('.sr-fixed').forEach(cell => {
   const index = [...cell.parentElement.children].indexOf(cell); cell.style.left = offsets[index] + 'px';
  });
  const latest = state.results.at(-1)?.ioa;
  find('point-rows').querySelectorAll('[data-point]').forEach(row => row.classList.toggle('sr-current',
   view.follow && Number(row.dataset.point) + 1 === latest));
  if (view.follow && latest && latest !== view.lastPoint && state.running) {
   const row = find('point-rows').querySelector(`[data-point="${latest - 1}"]`);
   const wrap = document.querySelector('.simulation-table');
   if (row) {
    const top = row.offsetTop - find('point-head').offsetHeight;
    if (top < wrap.scrollTop) wrap.scrollTop = top;
    else if (top + row.offsetHeight > wrap.scrollTop + wrap.clientHeight - find('point-head').offsetHeight)
     wrap.scrollTop = top + row.offsetHeight - wrap.clientHeight + find('point-head').offsetHeight;
   }
  }
  view.lastPoint = latest;
  resizeTable();
 }
 function badge(id, protocol, online) {
  const element = find(id);
  const text = online ? protocol === '104' ? '已连接' : '运行中' : protocol === '104' ? '未连接' : '未启动';
  element.dataset.tone = online ? 'connected' : 'neutral';
  element.innerHTML = `<span class="sr-protocol">${protocol}</span><span class="sr-status-dot" aria-hidden="true"></span><span class="sr-connection-status">${text}</span>`;
  element.setAttribute('aria-label', `${protocol}：${text}`);
  element.title = protocol === '104' ? `当前通道：远动机 ${state.active + 1}\n${state.channels[state.active]?.ip || '未设置'}` : 'IEC 61850 模拟服务';
 }
 function refreshControls() {
  if (!view.mounted) return;
  const frozen = state.running || sim.paused;
  const type = find('point-type').value;
  const currentResults = state.results.filter(row => row.type === type);
  const selectedCount = pointNames.filter((_, index) => sim.selected.has(index)).length;
  const passed = currentResults.filter(row => row.status === '通过').length;
  const failed = currentResults.filter(row => row.status === '异常').length;
  const counts = find('simulation-counts');
  setSimulationCounts(`<span>${type}总点数 <b>${pointNames.length}</b></span><span>已选 <b>${selectedCount}</b></span><span>已测 <b>${currentResults.length}</b></span><span class="good">通过 <b>${passed}</b></span>${exceptionFilterMarkup(failed)}`);
  counts.setAttribute('aria-label', `当前${type}校核统计`);
  counts.title = `仅统计当前${type}；总点数、已选不受搜索和异常筛选影响，已测、通过、异常为当前类型本轮执行结果。`;
  find('run').textContent = sim.paused ? '▷ 继续' : '▷ 开始';
  find('run').disabled = state.running || !state.connected || !state.server || !sim.selected.size;
  find('pause-run').textContent = 'Ⅱ 暂停';
  find('pause-run').disabled = !state.running;
  find('stop-run').textContent = '□ 结束';
  find('stop-run').disabled = !frozen;
  find('reset-run').disabled = frozen;
  find('sr-backend').disabled = frozen;
  workbench.querySelectorAll('[data-sr-type]').forEach(button => {
   button.classList.toggle('selected', button.dataset.srType === find('point-type').value);
   button.setAttribute('aria-pressed', String(button.dataset.srType === find('point-type').value));
   button.disabled = frozen;
  });
  find('sr-settings-grid').querySelectorAll('input,select').forEach(input => input.disabled = frozen);
  find('sr-settings').hidden = !view.settings;
  find('sr-settings-toggle').setAttribute('aria-expanded', String(view.settings));
  find('sr-selection-summary').textContent = `当前${type}已选 ${selectedCount} / ${pointNames.length} 个点位 · 使用表格复选框调整执行点位；开始后冻结校核参数。`;
  find('sr-filter-summary').textContent = `${find('point-scope').value} · 测试值 ${find('test-value').value} · 间隔 ${find('run-interval').value} ms · 双击点名查看详情`;
  badge('sr-104', '104', state.connected); badge('sr-61850', '61850', state.server);
  find('sr-report').disabled = frozen || !state.results.length;
  if (visible()) {
   find('global-status').textContent = find('run-progress').textContent;
   find('global-status').title = find('run-progress').textContent;
   find('connection-status').textContent = `当前通道：远动机 ${state.active + 1} · ${state.channels[state.active]?.ip || '未设置'}`;
  }
  arrangeColumns();
 }
 function refreshVisibility() {
  const shown = visible();
  document.body.classList.toggle('station-workbench-active', shown);
  workbench.hidden = !shown; footer.hidden = !shown;
  if (shown && !view.mounted) { mount(); renderPointHeader(); renderPoints(); }
  else if (!shown && view.mounted) { unmount(); renderPointHeader(); renderPoints(); }
  if (!shown) find('sr-column-menu').hidden = true;
  if (shown) refreshControls();
 }
 find('sr-settings-toggle').onclick = () => { view.settings = !view.settings; refreshControls(); };
 find('sr-follow').onchange = event => { view.follow = event.target.checked; arrangeColumns(); };
 workbench.querySelector('.sr-types').onclick = event => {
  const button = event.target.closest('[data-sr-type]');
  if (!button || state.running || sim.paused) return;
  if (button.dataset.srType === find('point-type').value) return;
  find('point-type').value = button.dataset.srType;
  find('point-type').dispatchEvent(new Event('change', {bubbles: true}));
  document.querySelector('.simulation-table').scrollTop = 0;
 };
 find('sr-report').onclick = () => { if (!state.running && !sim.paused && state.results.length) navigate('report'); };
 find('sr-help').onclick = () => modal('站内远动校核 · 本页帮助', '<p>选择点位类型，在校核设置中调整范围、测试值和执行间隔，用表格复选框选择点位，然后开始校核。</p><p>暂停后可继续或结束；开始后点位与校核参数冻结。按点名或 Reference 搜索、点击上方异常统计筛选和跟随执行用于查看结果；异常统计再次点击可取消筛选，筛选只影响显示，不改变已选点和执行范围，右键表头调整显示列；RCD 点号与点名保持固定，Reference 默认隐藏。</p><p>通道设置通过顶部“通道建立”进入，后台验证通过底部入口打开。任务结束后查看执行报告。</p><p class="muted">当前为网页评审原型，使用既有固定演示数据；不连接设备或产生真实校核结论。</p>');
 find('sr-backend').onclick = () => { if (!state.running && !sim.paused) { changeWorkspace('后台验证'); refreshVisibility(); } };
 const menu = find('sr-column-menu');
 function openColumns(event) {
  if (!view.mounted || !event.target.closest('[data-sr-column]')) return;
  event.preventDefault();
  menu.innerHTML = '<span class="sr-column-title">显示列</span>' + pointColumns().map((name, i) => `<label><input type="checkbox" data-sr-visible="${i}" ${view.hidden.has(i) ? '' : 'checked'} ${i < 2 ? 'disabled' : ''}>${name}</label>`).join('');
  menu.hidden = false;
  menu.style.left = Math.max(8, Math.min(event.clientX || event.target.getBoundingClientRect().left, innerWidth - 235)) + 'px';
  menu.style.top = Math.max(8, Math.min(event.clientY || event.target.getBoundingClientRect().bottom, innerHeight - menu.offsetHeight - 8)) + 'px';
 }
 find('point-head').addEventListener('contextmenu', openColumns);
 find('point-head').addEventListener('keydown', event => { if (event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')) openColumns(event); });
 menu.onchange = event => {
  if (!event.target.hasAttribute('data-sr-visible')) return;
  const column = Number(event.target.dataset.srVisible);
  event.target.checked ? view.hidden.delete(column) : view.hidden.add(column); arrangeColumns();
 };
 document.addEventListener('click', event => { if (!menu.contains(event.target)) menu.hidden = true; });
 document.addEventListener('keydown', event => { if (event.key === 'Escape') menu.hidden = true; });
 document.addEventListener('prototype-points-render', refreshControls);
 document.addEventListener('prototype-task-change', refreshControls);
 document.addEventListener('prototype-connection-change', refreshControls);
 document.addEventListener('prototype-navigation', refreshVisibility);
 find('mode').addEventListener('change', () => queueMicrotask(refreshVisibility));
 find('simulation-tabs').addEventListener('click', () => queueMicrotask(refreshVisibility));
 find('point-scope').addEventListener('change', refreshControls);
 find('run-interval').addEventListener('input', refreshControls);
 new MutationObserver(refreshControls).observe(find('run-progress'), {childList: true});
 addEventListener('resize', arrangeColumns);
 const query = new URLSearchParams(location.search);
 if (query.get('preview') === 'station') {
  find('mode').value = modeName; find('mode').dispatchEvent(new Event('change', {bubbles: true}));
  document.dispatchEvent(new CustomEvent('prototype-demo-services', {detail: {server: query.get('services') !== 'off', connected: query.get('services') !== 'off'}}));
  navigate('simulation');
 }
 refreshVisibility();
})();
