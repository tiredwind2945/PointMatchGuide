'use strict';
// Browser-only workbench for layout review, using the existing demo behavior.
(() => {
 const modeName = '主厂站自动对点';
 const find = id => document.getElementById(id);
 const page = find('page-simulation');
 if (!page) return;
 const query = new URLSearchParams(location.search);
 const fixture = query.get('fixture') === 'layout';
 const widths = [100, 240, 100, 220, 260, 110, 110, 280, 280, 90, 150, 300, 220];
 const headers = ['主站点号', '主站点名', 'RCD点号', 'RCD点名', '合成点子信号', '接收值',
  '转换值', 'RCD Reference', 'SCD 61850 Reference', '104品质', '状态', '说明', '时间'];
 const yxNames = ['全站事故总信号', '1号主变5011开关合位', '1号主变5011开关分位',
  '5011开关控制回路断线', '5011开关储能未完成', '5011 A相开关位置', '5011 B相开关位置',
  '5011 C相开关位置', '5011-1刀闸位置', '5011-2刀闸位置', '5011保护装置告警', '5011测控装置通信中断'];
 const ycNames = ['母线 A 相电压', '母线 B 相电压', '母线 C 相电压', '线路 A 相电流',
  '线路 B 相电流', '线路 C 相电流', '有功功率', '无功功率'];
 function makeRows(type, names, base) {
  return names.map((name, index) => {
   const composite = type === '遥信' && index === 0;
   const unmapped = !fixture && index === names.length - 1;
   const reference = `C_B5011X/LD0/${type === '遥信' ? `GGIO1.Ind${index + 1}.stVal` : `MMXU1.${['PhV.phsA', 'PhV.phsB', 'PhV.phsC', 'A.phsA', 'A.phsB', 'A.phsC', 'TotW', 'TotVAr'][index]}.mag.f`}`;
   return {key: `${type}:${base + index}`, type, ioa: base + index, name: fixture ? '主站1' : name,
    rcd: index + 7, rcdName: fixture ? 'RCD1' : name, unmapped,
    negative: !fixture && type === '遥信' && index === 2,
    rcdRef: `RTU/LD0/${type === '遥信' ? `GGIO1.Ind${index + 1}.stVal` : `MMXU1.MV${index + 1}.mag.f`}`,
    scdRef: unmapped ? '' : reference, child: 0,
    choices: composite && !fixture ? ['5011保护装置事故信号', '5011测控装置事故信号', '主变保护动作信号'] : [],
    received: '', converted: '', quality: '', status: unmapped ? 'UNMAPPED' : 'PENDING',
    reason: unmapped ? '缺少 SCD 关联' : '', time: ''};
  });
 }
 const rows = [...makeRows('遥信', fixture ? ['主站1'] : yxNames, 101),
  ...makeRows('遥测', fixture ? ['主站1'] : ycNames, 16385)];
 const view = {type: '遥信', search: '', failures: false, follow: true, highlighted: '',
  hidden: new Set([7, 8]), running: false, paused: false, ended: false, received: 0,
  unique: new Set(), cursor: 0, cycle: 0, clock: null, servicePhase: '', feedback: '就绪 · 已打开工程'};
 const workbench = document.createElement('div');
 workbench.id = 'master-workbench';
 workbench.hidden = true;
 workbench.innerHTML = `
  <div class="mw-filters">
   <div class="mw-controls">
    <div class="mw-segmented" role="group" aria-label="点位类型"><button data-mw-type="遥信" aria-pressed="true" class="selected">遥信</button><button data-mw-type="遥测" aria-pressed="false">遥测</button></div>
    <span class="mw-separator mw-type-separator" aria-hidden="true"></span>
    <div class="mw-actions">
    <label class="mw-follow"><input id="mw-follow" type="checkbox" role="switch" checked><span class="mw-switch" aria-hidden="true"></span><span>跟随接收</span></label>
    <span class="mw-separator" aria-hidden="true"></span>
    <button id="mw-start" class="primary">▷ 开始</button><button id="mw-pause" disabled>Ⅱ 暂停</button><button id="mw-stop" disabled>□ 结束</button>
    </div>
   </div>
   <div class="mw-display-actions">
    <input id="mw-search" type="search" aria-label="搜索主站点名、RCD 点名、子信号或 Reference" placeholder="搜索主站点名、RCD 点名、子信号或 Reference">
    <button id="mw-clear">清空显示</button>
    <details id="mw-filter-menu" class="review-filter-menu"><summary aria-label="筛选主厂站点位">筛选</summary><div class="review-filter-options"><label><input id="mw-filter-failures" type="checkbox" aria-controls="mw-table">异常</label></div></details>
   </div>
  </div>
  <div id="mw-table-wrap" class="mw-table-wrap"><table id="mw-table" aria-label="主厂站自动对点点表"><colgroup id="mw-cols"></colgroup><thead id="mw-head"></thead><tbody id="mw-rows"></tbody></table></div>
  <div id="mw-column-menu" class="mw-column-menu" aria-label="显示列" hidden></div>`;
 page.append(workbench);
 const statusbar = document.querySelector('.statusbar');
 const footer = document.createElement('span');
 footer.id = 'master-footer-actions';
 footer.hidden = true;
 footer.innerHTML = '<span class="review-footer-connection"><span class="mw-connections review-connections"><span id="mw-104" class="mw-connection" role="status"></span><span class="mw-connection-divider" aria-hidden="true"></span><span id="mw-61850" class="mw-connection" role="status"></span></span></span><span class="review-footer-meta"><span id="mw-counts" title="已收到点数按可唯一对应的主站点去重，歧义点不计入；点值接收逐条累计。重复上送只增加次数，转发结果请看表格状态。"></span><span id="mw-footer-message" class="review-footer-message" role="status" hidden></span></span><span class="review-footer-actions"><button id="mw-help">本页帮助</button><button id="mw-report" disabled>查看执行报告</button></span>';
 statusbar.append(footer);
 const selected = () => state.tab === modeName && find('mode').value === modeName;
 const visible = () => selected() && !page.hidden;
 const activeColumns = () => headers.map((_, index) => index).filter(index => !view.hidden.has(index));
 const failure = row => !['PENDING', 'UPDATED', 'PAUSED'].includes(row.status);
 function statusText(row) {
  return ({PENDING: '待接收', UPDATED: '模型已更新', PAUSED: '暂停未转发'})[row.status]
   || (row.status === 'UNMAPPED' && !row.time ? '不可转发' : row.status);
 }
 function cells(row) {
  return [row.ioa, row.name, row.rcd, row.rcdName, row.choices[row.child] || '—', row.received,
   row.converted, row.rcdRef, row.scdRef, row.quality, statusText(row), row.reason, row.time];
 }
 function filtered() {
  const search = view.search.trim().toLowerCase();
  return rows.filter(row => row.type === view.type && (!view.failures || failure(row))
   && [row.name, row.rcdName, row.choices[row.child] || '', row.rcdRef, row.scdRef]
    .join(' ').toLowerCase().includes(search));
 }
 function resizeTable() {
  if (!visible()) return;
  const tableWrap = find('mw-table-wrap');
  const main = page.parentElement;
  const remaining = main.getBoundingClientRect().bottom
   - parseFloat(getComputedStyle(main).paddingBottom) - tableWrap.getBoundingClientRect().top;
  tableWrap.style.maxHeight = Math.max(96, remaining) + 'px';
 }
 function renderTable() {
  const columns = activeColumns();
  const table = find('mw-table');
  table.style.minWidth = columns.reduce((sum, index) => sum + widths[index], 0) + 'px';
  find('mw-cols').innerHTML = columns.map(index => `<col style="width:${widths[index]}px">`).join('');
  find('mw-head').innerHTML = '<tr>' + columns.map(index => `<th tabindex="0" data-mw-column="${index}" class="${index < 2 ? 'mw-fixed mw-fixed-' + index : ''}" title="右键选择显示列">${headers[index]}</th>`).join('') + '</tr>';
  const displayed = filtered();
  find('mw-rows').innerHTML = displayed.map(row => {
   const values = cells(row);
   return `<tr data-mw-key="${row.key}" class="${view.follow && row.key === view.highlighted ? 'mw-received' : ''}">`
    + columns.map(index => {
     const tone = index === 10 ? row.status === 'UPDATED' ? 'mw-good' : failure(row) ? 'mw-bad' : row.status === 'PAUSED' ? 'mw-pending' : ''
      : index === 9 && row.quality && row.quality !== '正常' ? 'mw-bad' : '';
     const content = index === 4 && row.choices.length ? `<select data-mw-child="${row.key}" aria-label="${escapeHtml(row.name)}合成点子信号" ${view.running ? 'disabled' : ''}>${row.choices.map((choice, i) => `<option value="${i}" ${i === row.child ? 'selected' : ''}>${escapeHtml(choice)}</option>`).join('')}</select>` : escapeHtml(values[index]);
     return `<td class="${index < 2 ? 'mw-fixed mw-fixed-' + index : ''} ${tone}" title="${escapeHtml(values[index])}">${content}</td>`;
    }).join('') + '</tr>';
  }).join('') || `<tr><td class="mw-empty" colspan="${columns.length}">没有符合条件的点位</td></tr>`;
  resizeTable();
 }
 function badge(id, protocol, connected, pending) {
  const element = find(id);
  element.dataset.tone = connected ? 'connected' : pending ? 'pending' : 'neutral';
  const status = connected ? '已连接' : pending ? protocol === '104' ? '连接中' : '启动中' : protocol === '104' || state.server ? '未连接' : '未启动';
  element.innerHTML = `<span class="mw-protocol">${escapeHtml(protocol)}</span><span class="mw-status-dot" aria-hidden="true"></span><span class="mw-connection-status">${escapeHtml(status)}</span>`;
  element.setAttribute('aria-label', `${protocol}：${status}`);
  element.title = protocol === '104' ? `主站对点模块 · 104\n${state.channels[0]?.ip || '未配置'}` : `IEC 61850 · ${state.server ? '服务端运行中' : '服务端未启动'}\nMMS 会话：${connected ? '1' : '0'}`;
 }
 function renderFooter() {
  if (!visible()) return;
  find('mw-report').disabled = view.running || !view.ended;
  const message = find('mw-footer-message');
  message.textContent = view.feedback;
  message.title = view.feedback;
  message.hidden = !view.feedback || /^(就绪|已打开工程)/.test(view.feedback);
 }
 function render() {
  find('mw-counts').textContent = `已收到点数 ${view.unique.size}/${rows.length} · 点值接收 ${view.received} 次`;
  find('mw-filter-failures').checked = view.failures;
  find('mw-filter-menu').classList.toggle('has-filter', view.failures);
  find('mw-start').disabled = view.running || !state.connected || !state.server || view.servicePhase === 'connecting';
  find('mw-pause').disabled = !view.running;
  find('mw-pause').textContent = view.paused ? '▷ 继续' : 'Ⅱ 暂停';
  find('mw-stop').disabled = !view.running;
  find('mw-clear').disabled = view.running;
  const pending = view.servicePhase === 'connecting';
  badge('mw-104', '104', state.connected, pending);
  badge('mw-61850', '61850', state.connected && state.server, pending);
  workbench.querySelectorAll('[data-mw-type]').forEach(button => {
   button.classList.toggle('selected', button.dataset.mwType === view.type);
   button.setAttribute('aria-pressed', String(button.dataset.mwType === view.type));
  });
  renderTable(); renderFooter();
 }
 function resetDisplay() {
  rows.forEach(row => { row.received = ''; row.converted = ''; row.quality = ''; row.time = '';
   row.status = row.unmapped ? 'UNMAPPED' : 'PENDING'; row.reason = row.unmapped ? '缺少 SCD 关联' : ''; });
  view.received = 0; view.unique.clear(); view.highlighted = ''; view.cursor = 0; view.cycle = 0;
  view.failures = false;
 }
 function shareReport() {
  if (report.task?.mode !== modeName) return;
  report.task.status = view.running ? view.paused ? '已暂停' : '执行中' : '已停止';
  renderReport();
 }
 // Place exceptional samples early, so a brief review can inspect each state.
 const sampleOrder = fixture ? rows : [rows[0], rows[3], rows[11], rows[1], rows[12], rows[5], rows[14], rows[19],
  ...rows.filter((_, index) => ![0, 3, 11, 1, 12, 5, 14, 19].includes(index))];
 function receive() {
  if (!view.running || !selected()) return;
  const row = sampleOrder[view.cursor % sampleOrder.length];
  view.cycle = Math.floor(view.cursor / sampleOrder.length);
  view.cursor += 1;
  const index = rows.indexOf(row);
  const value = row.type === '遥信' ? ((index + view.cycle) % 2 ? '分' : '合') : (220.3 + (index - (fixture ? 1 : 12)) * 2.15 + view.cycle * .1).toFixed(2);
  row.received = value;
  row.converted = view.paused || row.unmapped ? '' : row.negative ? value === '合' ? '分' : '合' : value;
  row.quality = !fixture && (index === 3 || index === 14) ? row.type === '遥测' ? '溢出' : '无效' : '正常';
  row.time = new Date().toLocaleString('sv-SE', {timeZone: 'Asia/Shanghai'}) + '.' + String(new Date().getMilliseconds()).padStart(3, '0');
  row.status = view.paused ? 'PAUSED' : row.unmapped ? 'UNMAPPED' : !fixture && index === 5 && view.cycle === 0 ? 'SEND_FAILED' : 'UPDATED';
  row.reason = view.paused ? '暂停期间收到，未转发' : row.unmapped ? '未找到可执行的主站点路由'
   : row.status === 'SEND_FAILED' ? '61850 模型更新请求被拒绝' : 'P6 模型已更新并提交 Report 处理（客户端需启用 RptEna）';
  view.received += 1; view.unique.add(row.key);
  if (view.follow) view.highlighted = row.key;
  if (!view.paused) {
   const result = {ioa: row.ioa, name: row.name, type: row.type, value, actual: row.converted || '—',
    status: row.status === 'UPDATED' ? '通过' : '异常', reason: row.status === 'UPDATED' ? '—' : row.reason, time: row.time};
   const prior = state.results.findIndex(item => item.ioa === row.ioa);
   if (prior >= 0) state.results[prior] = result; else state.results.push(result);
  }
  render(); shareReport();
  if (view.follow && row.type === view.type) requestAnimationFrame(() => {
   const item = [...find('mw-rows').children].find(element => element.dataset.mwKey === row.key);
   const wrap = find('mw-table-wrap');
   if (!item || !visible()) return;
   const top = item.offsetTop - find('mw-head').offsetHeight;
   if (top < wrap.scrollTop) wrap.scrollTop = top;
   else if (top + item.offsetHeight > wrap.scrollTop + wrap.clientHeight - find('mw-head').offsetHeight)
    wrap.scrollTop = top + item.offsetHeight - wrap.clientHeight + find('mw-head').offsetHeight;
  });
 }
 function start() {
  if (view.running || !state.connected || !state.server || !selected()) return;
  resetDisplay(); view.running = true; view.paused = false; view.ended = false;
  state.running = true; sim.paused = false; state.results = [];
  report.task = {mode: modeName, channel: 1, started: new Date().toLocaleString('sv-SE', {timeZone: 'Asia/Shanghai'}), total: rows.length, status: '执行中'};
  view.feedback = '转发运行中，等待主站点值。';
  view.clock = setInterval(receive, 1200);
  log('主厂站转发已开始，等待主站点值'); render(); shareReport();
 }
 function stop(feedback = '转发已结束，记录已保存。') {
  clearInterval(view.clock); view.clock = null;
  const ownedRun = view.running;
  view.running = false; view.paused = false; view.ended ||= ownedRun;
  if (ownedRun) { state.running = false; sim.paused = false; }
  view.feedback = feedback; shareReport(); render();
 }
 function setServices(phase) {
  if (view.running) stop('通信中断，转发已结束。');
  view.servicePhase = phase === 'connecting' ? phase : '';
  document.dispatchEvent(new CustomEvent('prototype-demo-services', {detail: {server: phase === 'ready', connected: phase === 'ready'}}));
  render();
 }
 find('mw-start').onclick = start;
 find('mw-pause').onclick = () => {
  if (!view.running) return;
  view.paused = !view.paused;
  view.feedback = view.paused ? '转发已暂停；接收值继续记录。' : '转发已继续，等待主站点值。';
  log(view.paused ? '主厂站转发已暂停' : '主厂站转发已继续'); render(); shareReport();
 };
 find('mw-stop').onclick = () => { if (view.running) { log('主厂站转发已停止'); stop(); } };
 find('mw-clear').onclick = () => {
  if (view.running) return;
  resetDisplay(); view.feedback = '就绪 · 显示已清空'; render();
 };
 find('mw-follow').onchange = event => {
  view.follow = event.target.checked; if (!view.follow) view.highlighted = ''; renderTable();
 };
 function applyFilter() { view.highlighted = ''; find('mw-table-wrap').scrollTop = 0; render(); }
 find('mw-search').oninput = event => { view.search = event.target.value; applyFilter(); };
 find('mw-filter-failures').onchange = event => { view.failures = event.target.checked; applyFilter(); };
 workbench.querySelector('.mw-segmented').onclick = event => {
  const button = event.target.closest('[data-mw-type]');
  if (button) { view.type = button.dataset.mwType; applyFilter(); }
 };
 find('mw-rows').onchange = event => {
  const key = event.target.dataset.mwChild;
  if (!key || view.running) return;
  const row = rows.find(item => item.key === key); row.child = Number(event.target.value);
  row.scdRef = `C_B5011X/LD0/GGIO${row.child + 1}.Ind1.stVal`; renderTable();
 };
 const menu = find('mw-column-menu');
 function openColumns(event) {
  if (!event.target.closest('[data-mw-column]')) return;
  event.preventDefault();
  menu.innerHTML = '<span class="mw-column-title">显示列</span>' + headers.map((header, index) =>
   `<label><input type="checkbox" data-mw-visible="${index}" ${view.hidden.has(index) ? '' : 'checked'} ${index < 2 ? 'disabled' : ''}>${header}</label>`).join('');
  menu.hidden = false;
  menu.style.left = Math.max(8, Math.min(event.clientX || event.target.getBoundingClientRect().left, innerWidth - 235)) + 'px';
  menu.style.top = Math.max(8, Math.min(event.clientY || event.target.getBoundingClientRect().bottom, innerHeight - menu.offsetHeight - 8)) + 'px';
 }
 find('mw-head').oncontextmenu = openColumns;
 find('mw-head').onkeydown = event => { if (event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')) openColumns(event); };
 menu.onchange = event => {
  const column = Number(event.target.dataset.mwVisible);
  event.target.checked ? view.hidden.delete(column) : view.hidden.add(column); renderTable();
 };
 document.addEventListener('click', event => {
  if (!menu.contains(event.target)) menu.hidden = true;
  if (!find('mw-filter-menu').contains(event.target)) find('mw-filter-menu').open = false;
 });
 document.addEventListener('keydown', event => {
  if (event.key === 'Escape') {
   menu.hidden = true;
   const filterMenu = find('mw-filter-menu');
   if (filterMenu.open) { filterMenu.open = false; filterMenu.querySelector('summary').focus(); }
  }
 });
 find('mw-report').onclick = () => { if (!view.running && view.ended) navigate('report'); };
 find('mw-help').onclick = () => modal('主厂站自动对点', '<p>开始转发后，主站点值依次更新到对应 61850 模型。暂停期间继续接收并记录，停止后查看执行报告。</p><p>切换遥信、遥测查看同一批次；在“筛选”中勾选“异常”只显示当前类型异常点，取消勾选恢复全部。筛选不影响接收或转发，搜索不改变接收统计。</p><p>在表头右键可显示 Reference 列，合成点可在开始前选择子信号。</p>');
 let wasSelected = false;
 function refreshVisibility() {
  if (!selected() && view.running) stop();
  if (selected() && !wasSelected && report.task?.mode !== modeName) {
   resetDisplay(); view.ended = false; view.feedback = '就绪 · 已打开工程';
  }
  wasSelected = selected();
  const shown = visible();
  workbench.hidden = !shown; footer.hidden = !shown;
  document.body.classList.toggle('master-workbench-active', shown);
  if (!shown) { menu.hidden = true; find('mw-filter-menu').open = false; }
  if (shown) render();
 }
 document.addEventListener('prototype-navigation', refreshVisibility);
 document.addEventListener('prototype-connection-change', () => {
  if (view.running && (!state.connected || !state.server)) stop('通信中断，转发已结束。');
  if (state.connected && state.server) view.servicePhase = '';
  if (selected()) render();
 });
 find('mode').addEventListener('change', () => queueMicrotask(refreshVisibility));
 find('simulation-tabs').addEventListener('click', () => queueMicrotask(refreshVisibility));
 new MutationObserver(refreshVisibility).observe(page, {attributes: true, attributeFilter: ['hidden']});
 addEventListener('resize', resizeTable);
 addEventListener('pagehide', () => clearInterval(view.clock));
 document.addEventListener('click', event => {
  const reportButton = event.target.closest('[data-go="report"]');
  if (reportButton && selected() && view.running) { event.preventDefault(); event.stopImmediatePropagation(); toast('请先停止转发，再查看执行报告'); }
 }, true);
 if (query.get('preview') === 'master') {
  find('mode').value = modeName;
  find('mode').dispatchEvent(new Event('change', {bubbles: true}));
  setServices(query.get('services') || 'ready'); navigate('simulation');
 } else if (selected() && query.has('services')) setServices(query.get('services'));
 refreshVisibility();
})();
