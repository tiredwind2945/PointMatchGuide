'use strict';
// Review-only state: model writes, connections and reports below stay in this browser.
(() => {
 const find = id => document.getElementById(id);
 const page = find('page-simulation');
 if (!page || find('sequence-workbench')) return;
 const esc = escapeHtml;
 const columns = [
  ['masterNo', '主站点号', 100], ['name', '主站点名', 240],
  ['rcdNo', 'RCD点号', 100], ['rcdName', 'RCD点名', 220],
  ['next', '下次发送值', 136], ['status', '本地模型状态', 172],
  ['sent', '发送值', 110], ['child', '子信号', 240], ['ied', 'IED', 130],
  ['mapping', '映射状态', 220], ['reason', '不可执行原因', 270], ['reference', '61850 Reference', 300],
  ['time', '时间', 210]
 ];
 const analogNames = ['母线 A 相电压', '母线 B 相电压', '母线 C 相电压',
  '线路 A 相电流', '线路 B 相电流', '线路 C 相电流', '有功功率', '无功功率'];
 const analogLeaves = ['PhV$phsA', 'PhV$phsB', 'PhV$phsC', 'A$phsA', 'A$phsB', 'A$phsC', 'TotW', 'TotVAr'];
 // Names and IEDs reuse the existing review sample; references use the repository's MMS form.
 const points = [...pointNames.map((name, index) => ({
  id: 'yx-' + index, type: '遥信', masterNo: index + 1, name, rcdNo: index + 101,
  rcdName: name, ied: 'C_B5011X', reference: `C_B5011XLD0/GGIO1$ST$Alm${index + 1}$stVal`,
  missing: index === 10, fails: false, choice: 0,
  children: index === 0 ? [
   {name: '智能终端事故总信号', reference: 'C_B5011XLD0/GGIO1$ST$Alm1$stVal'},
   {name: '智能终端B事故总信号', reference: 'C_B5011XLD0/GGIO1$ST$Alm2$stVal'}
  ] : []
 })), ...analogNames.map((name, index) => ({
  id: 'yc-' + index, type: '遥测', masterNo: index + 1001, name,
  rcdNo: index + 201, rcdName: name, ied: 'C_B5011X',
  reference: `C_B5011XMEAS/CBMMXU1$MX$${analogLeaves[index]}${index < 6 ? '$cVal$mag$f' : '$mag$f'}`,
  missing: false, fails: index === 6, children: [], choice: 0
 }))];
 const local = {active: false, sending: null, type: '遥信', query: '', onlyErrors: false, displayCleared: false,
  offset: 1, results: new Map(), attempts: new Map(), coverage: new Map(),
  models: new Map(), analogNext: new Map(), hiddenColumns: new Set(['ied', 'reference', 'time']),
  started: '', ended: false, generation: 0, timer: null, highlighted: '',
  message: '待开始 · 开始批次后，双击主站点名发送', tone: 'neutral', scenario: 'ready', records: []};
 points.forEach(point => {
  if (point.type === '遥测') local.analogNext.set(point.id, point.rcdNo + local.offset);
 });
 const host = document.createElement('section');
 host.id = 'sequence-workbench';
 host.className = 'sequence-workbench';
 host.setAttribute('aria-label', '顺序转发手动批次工作台');
 host.hidden = true;
 host.innerHTML = `
  <div class="seq-filters">
   <div id="seq-types" class="seq-segmented" role="group" aria-label="点类型"><button data-seq-type="遥信" aria-pressed="true">遥信</button><button data-seq-type="遥测" aria-pressed="false">遥测</button></div>
   <div class="seq-actions seq-batch-actions">
    <button id="seq-start" class="primary">▷ 开始</button>
    <button id="seq-end" disabled>□ 结束</button>
   </div>
   <label id="seq-offset-field" class="seq-offset" hidden><span>遥测偏移量</span><input id="seq-offset" type="number" value="1" step="any" aria-label="遥测偏移量"></label>
   <div class="seq-filter-actions">
    <input id="seq-search" placeholder="搜索点名、子信号、IED 或 Reference" aria-label="搜索顺序转发点位">
    <button id="seq-clear-display" title="仅清空本页结果显示，保留批次报告和下次发送值">清空显示</button>
    <details id="seq-filter-menu" class="seq-filter-menu review-filter">
     <summary aria-controls="seq-filter-options">筛选 <span aria-hidden="true">▾</span></summary>
     <div id="seq-filter-options" class="seq-filter-options"><label><input id="seq-only-errors" type="checkbox" aria-controls="seq-rows">异常</label></div>
    </details>
   </div>
  </div>
  <div class="seq-table-wrap" tabindex="0" aria-label="顺序转发点表，可水平滚动">
   <table id="seq-table"><colgroup id="seq-cols"></colgroup><thead id="seq-head"></thead><tbody id="seq-rows"></tbody></table>
  </div>
  <div id="seq-columns-menu" class="seq-columns-menu" aria-label="显示列" hidden></div>`;
 page.appendChild(host);
 const statusbar = document.querySelector('.statusbar');
 const footer = document.createElement('span');
 footer.id = 'sequence-footer-actions'; footer.hidden = true;
 footer.innerHTML = '<span class="review-footer-connection"><span class="seq-connections review-connections"><span id="seq-connection" class="seq-connection" role="status"><span class="seq-protocol">61850</span><span class="seq-connection-dot" aria-hidden="true"></span><span class="seq-connection-label"></span></span></span></span><span class="review-footer-meta seq-footer-meta"><span id="seq-counts" class="seq-counts"></span><span id="seq-visible" class="seq-visible" hidden></span></span><span class="review-footer-actions"><button id="seq-help">本页帮助</button><button id="seq-report" disabled>查看批次报告 →</button></span>';
 statusbar.appendChild(footer);
 const selected = () => state.tab === '顺序转发' && find('mode').value === '顺序转发';
 const visibleColumns = () => columns.filter(([key]) => !local.hiddenColumns.has(key));
 const referenceFor = point => point.children.length ? point.children[point.choice].reference : point.reference;
 const format = value => Number(value.toPrecision(12)).toString();
 const successful = () => [...local.results.values()].filter(result => result.status === 'success').length;
 const failed = () => [...local.results.values()].filter(result => result.status === 'failed').length;
 const attempted = () => [...local.attempts.values()].reduce((total, count) => total + count, 0);
 function setMessage(message, tone = 'neutral') {
  local.message = message; local.tone = tone;
  if (selected() && !page.hidden) {
   find('global-status').textContent = message; find('global-status').title = message;
   find('global-status').dataset.seqTone = tone;
  }
 }
 function note(message, tone = 'neutral') {
  setMessage(message, tone);
  local.records.unshift({time: new Date().toLocaleTimeString('zh-CN'), message});
  log('顺序转发（演示）：' + message);
 }
 function services(server) {
  document.dispatchEvent(new CustomEvent('prototype-demo-services', {detail: {server, connected: false}}));
  // Keeps the extension usable when loaded without the optional channel-startup extension.
  if (state.server !== server) {state.server = server; updateConnection();}
 }
 function nextValue(point) {
  if (point.missing) return '—';
  if (point.type === '遥测') return format(local.analogNext.get(point.id));
  return local.models.get(referenceFor(point)) ? '合 → 分' : '分 → 合';
 }
 function reasonFor(point) {
  if (point.missing) return '未找到同类型 SCD 映射';
  const result = displayedResult(point);
  if (result?.status === 'failed') return result.reason;
  return !state.server ? '61850 服务未启动或连接已断开' : '—';
 }
 function mappingFor(point) {
  return point.missing ? '未关联 SCD' : point.children.length ? '合成信号 → 子信号' : 'RCD → SCD 已关联';
 }
 function statusFor(point) {
  if (point.missing) return ['不可执行', 'unavailable'];
  if (local.sending?.id === point.id) return ['正在更新…', 'sending'];
  const result = displayedResult(point);
  if (result) return result.status === 'success' ? ['本地模型成功', 'success'] : ['模型更新失败', 'failed'];
  return [local.active ? (state.server ? '本批次待转发' : '等待恢复连接') : '可执行', 'neutral'];
 }
 function isException(point) {
  return point.missing || displayedResult(point)?.status === 'failed';
 }
 function displayedResult(point) {return local.displayCleared ? undefined : local.results.get(point.id);}
 function rowMatches(point) {
  const haystack = [point.name, point.rcdName, point.ied,
   referenceFor(point), point.children[point.choice]?.name || '', mappingFor(point), reasonFor(point)].join(' ').toLowerCase();
  return point.type === local.type && (!local.onlyErrors || isException(point))
   && haystack.includes(local.query.trim().toLowerCase());
 }
 function cell(point, key) {
  const result = displayedResult(point);
  if (key === 'name') return `<button class="seq-point-name" data-seq-point="${point.id}" title="${esc(point.name)} · 双击发送" aria-label="${esc(point.name)}，双击或按 Enter 发送">${esc(point.name)}</button>`;
  if (key === 'next') return `<span class="seq-next-value">${esc(nextValue(point))}</span>`;
  if (key === 'status') {const [text, tone] = statusFor(point); return `<span class="seq-model-status" data-tone="${tone}">${esc(text)}</span>`;}
  if (key === 'sent') return esc(result?.value || '—');
  if (key === 'child') return point.children.length ? `<select class="seq-child-choice" data-seq-child="${point.id}" aria-label="${esc(point.name)}的子信号" ${local.sending ? 'disabled' : ''}>${point.children.map((child, index) => `<option value="${index}" ${index === point.choice ? 'selected' : ''}>${esc(child.name)}</option>`).join('')}</select>` : '—';
  if (key === 'mapping') return esc(mappingFor(point));
  if (key === 'reason') return `<span class="${point.missing || result?.status === 'failed' ? 'seq-error-text' : 'seq-reason'}">${esc(reasonFor(point))}</span>`;
  if (key === 'reference') return esc(point.missing ? '—' : referenceFor(point));
  if (key === 'time') return esc(result?.time || '—');
  return esc(point[key]);
 }
 function renderTable() {
  const visible = visibleColumns();
  const width = visible.reduce((sum, [, , size]) => sum + size, 0);
  find('seq-table').style.width = width + 'px';
  find('seq-cols').innerHTML = visible.map(([, , size]) => `<col style="width:${size}px">`).join('');
  find('seq-head').innerHTML = '<tr>' + visible.map(([key, label]) => `<th scope="col" data-seq-column="${key}" title="右键表头设置显示列">${label}</th>`).join('') + '</tr>';
  const rows = points.filter(rowMatches);
  find('seq-rows').innerHTML = rows.map(point => `<tr data-seq-row="${point.id}" class="${point.id === local.highlighted ? 'seq-highlighted' : ''} ${point.missing ? 'seq-unavailable-row' : ''}">${visible.map(([key]) => `<td data-seq-cell="${key}">${cell(point, key)}</td>`).join('')}</tr>`).join('')
   || `<tr><td colspan="${visible.length}" class="seq-no-match">没有符合筛选条件的点位，请调整搜索内容或筛选分类。</td></tr>`;
  find('seq-visible').textContent = `显示 ${rows.length} / ${points.filter(point => point.type === local.type).length} 点`;
  resizeWorkbench();
 }
 function resizeWorkbench() {
  if (!selected() || page.hidden) return;
  const main = page.closest('main'), style = getComputedStyle(main);
  const available = main.clientHeight - parseFloat(style.paddingTop) - parseFloat(style.paddingBottom);
  host.style.height = Math.max(240, available) + 'px';
 }
 function render() {
  const current = selected();
  host.hidden = !current;
  page.classList.toggle('sequence-preview-active', current);
  document.body.classList.toggle('sequence-preview-visible', current && !page.hidden);
  footer.hidden = !current || page.hidden;
  if (!current) {closeMenus(); return;}
  const typePoints = points.filter(point => point.type === local.type);
  const successes = typePoints.filter(point => displayedResult(point)?.status === 'success').length;
  const failures = typePoints.filter(point => displayedResult(point)?.status === 'failed').length;
  const exceptions = typePoints.filter(isException).length;
  const totalsHint = `${local.type}点表总点数，包含不可执行点；不受搜索或异常筛选影响。`;
  const successHint = `本批次${local.type}点位最近一次本地模型更新成功的点数；同一点重复更新只计1点。成功不代表双状态覆盖完成或外部系统验收通过。`;
  const failureHint = `本批次${local.type}点位最近一次本地模型更新失败的点数；未发送、不可执行点不计入。重试成功后从失败点数移入成功点数。`;
  find('seq-counts').innerHTML = `<span title="${esc(totalsHint)}">${local.type}总点数 <b>${typePoints.length}</b> 点</span><span class="seq-batch-counts"><span>本批次模型更新</span><span title="${esc(successHint)}">成功 <b>${successes}</b> 点</span><span class="seq-count-separator" aria-hidden="true">·</span><span title="${esc(failureHint)}">失败 <b>${failures}</b> 点</span></span>`;
  find('seq-counts').title = `${local.type}总点数 ${typePoints.length} 点 · 本批次模型更新成功 ${successes} 点、失败 ${failures} 点 · 异常 ${exceptions} 点（不可执行或模型更新失败）。各点按最近一次结果统计，重复更新不累加；不受筛选影响。`;
  find('seq-start').disabled = local.active || !state.server || !!local.sending;
  find('seq-end').disabled = !local.active || !!local.sending;
  find('seq-clear-display').disabled = local.active || !!local.sending;
  find('seq-only-errors').checked = local.onlyErrors;
  find('seq-filter-menu').classList.toggle('is-active', local.onlyErrors);
  find('seq-connection').querySelector('.seq-connection-label').textContent = state.server ? '已连接' : local.active ? '连接断开' : '未启动';
  find('seq-connection').dataset.tone = state.server ? 'connected' : local.active ? 'failed' : 'neutral';
  find('seq-connection').title = '浏览器模拟连接 · 不访问真实通信服务';
  find('seq-report').disabled = !local.ended || !attempted();
  find('seq-offset-field').hidden = local.type !== '遥测';
  find('seq-offset').disabled = local.active || !!local.sending;
  find('seq-search').value = local.query;
  host.querySelectorAll('[data-seq-type]').forEach(button => button.setAttribute('aria-pressed', String(button.dataset.seqType === local.type)));
  setMessage(local.message, local.tone);
  if (!page.hidden) find('connection-status').textContent = `61850 ${state.server ? '已连接' : '未连接'}　|　${local.active ? '手动批次中' : local.ended ? '批次已结束' : '待开始'}`;
  renderTable();
 }
 function syncReport() {
  if (!selected() || !local.started) return;
  state.results = points.filter(point => local.results.has(point.id)).map(point => {
   const result = local.results.get(point.id);
   return {ioa: point.masterNo, name: point.name, type: point.type, value: result.value,
    status: result.status === 'success' ? '通过' : '异常', time: result.time,
    actual: result.status === 'success' ? result.value : '—', reason: result.reason || '—'};
  });
  report.task = {mode: '顺序转发', channel: 1, started: local.started,
   total: points.filter(point => !point.missing).length,
   status: local.active ? (state.server ? '手动批次中' : '断链 · 批次保留') : local.ended ? '手动结束 · 本地模型结果' : '已取消空批次'};
  renderReport();
 }
 function resetBatch() {
  clearTimeout(local.timer); local.generation++; local.sending = null;
  local.results.clear(); local.attempts.clear(); local.coverage.clear(); local.records = [];
  local.highlighted = ''; local.ended = false; local.started = '';
  local.displayCleared = false;
 }
 function startBatch() {
  if (!selected() || local.active || !state.server) return;
  resetBatch(); local.active = true; state.running = true; sim.paused = false;
  state.results = []; report.task = null;
  local.started = new Date().toLocaleString('sv-SE'); local.scenario = 'active';
  note('手动批次已开始 · 遥信与遥测共用本轮，双击主站点名发送');
  render(); syncReport();
 }
 function completePoint(point, value, success, reason = '') {
  local.displayCleared = false;
  const time = new Date().toLocaleString('sv-SE');
  local.results.set(point.id, {status: success ? 'success' : 'failed', value: point.type === '遥信' ? (value ? '合' : '分') : format(value), reason, time});
  local.attempts.set(point.id, (local.attempts.get(point.id) || 0) + 1);
  if (success) {
   if (!local.coverage.has(point.id)) local.coverage.set(point.id, new Set());
   local.coverage.get(point.id).add(value);
   if (point.type === '遥信') local.models.set(referenceFor(point), value);
   else local.analogNext.set(point.id, value + local.offset);
  }
 }
 function sendPoint(point) {
  if (!selected() || !point) return;
  if (!local.active) return setMessage('请先开始手动转发批次');
  if (local.sending) return setMessage('正在更新一个点位，请等待本次回执');
  if (point.missing) return setMessage(point.name + ' · 未找到同类型 SCD 映射，无法发送', 'failed');
  if (!state.server) return setMessage('61850 连接已断开 · 本批次保留，恢复后请重新双击发送', 'failed');
  const value = point.type === '遥信' ? !local.models.get(referenceFor(point)) : local.analogNext.get(point.id);
  const generation = ++local.generation;
  local.sending = {id: point.id, value}; local.highlighted = point.id;
  setMessage(point.name + ' · 正在等待模拟模型更新回执'); render();
  local.timer = setTimeout(() => {
   if (generation !== local.generation || !local.sending) return;
   const success = state.server && !point.fails;
   const reason = !state.server ? '连接断开，本次更新未完成' : point.fails ? '模拟模型写入失败；下次发送值保持不变' : '';
   completePoint(point, value, success, reason);
   local.sending = null; local.timer = null;
   note(point.name + ' · ' + (success ? '本地模型更新成功' : reason), success ? 'success' : 'failed');
   render(); syncReport();
  }, 720);
 }
 function cancelSendingForDisconnect() {
  if (!local.sending) return;
  const point = points.find(item => item.id === local.sending.id), value = local.sending.value;
  clearTimeout(local.timer); local.timer = null; local.generation++; local.sending = null;
  completePoint(point, value, false, '连接断开，本次更新未完成；恢复后请手动重试');
 }
 function finishBatch() {
  if (!local.active || local.sending) return;
  local.active = false; state.running = false; sim.paused = false;
  local.ended = attempted() > 0; local.scenario = local.ended ? 'ended' : 'ready';
  note(local.ended ? '批次已结束 · 本地模型结果已保留，可查看演示报告' : '空批次已取消 · 不生成报告');
  if (!local.ended) {local.started = ''; state.results = []; report.task = null; renderReport();}
  else syncReport();
  render();
 }
 function requestFinish() {
  if (local.sending) return setMessage('请等待本次模型更新回执后结束批次');
  if (!local.active) return;
  const executable = points.filter(point => !point.missing);
  const unattemptedYX = executable.filter(point => point.type === '遥信' && !local.attempts.has(point.id)).length;
  const unattemptedYC = executable.filter(point => point.type === '遥测' && !local.attempts.has(point.id)).length;
  const single = executable.filter(point => point.type === '遥信' && local.coverage.get(point.id)?.size === 1).length;
  if (attempted() && !unattemptedYX && !unattemptedYC && !single) {finishBatch(); return;}
  const empty = !attempted();
  modal(empty ? '取消空批次' : '本轮手动转发尚未完成', `<div class="seq-confirmation"><p>${empty ? '本批次没有发送尝试。确认结束后取消空批次，不生成报告。' : '当前两种点类型共用这一批次。仍然结束将保留未完成的本地模型报告。'}</p><div class="seq-coverage-summary"><span>遥信未发送 <b>${unattemptedYX}</b></span><span>遥测未发送 <b>${unattemptedYC}</b></span><span>遥信仅覆盖一种状态 <b>${single}</b></span></div><p class="muted">成功仅表示本工具的本地模型更新，不代表外部系统验收通过。</p><div class="seq-dialog-actions"><button id="seq-continue-batch">继续转发</button><button id="seq-confirm-end" class="primary">${empty ? '确认取消空批次' : '确认结束'}</button></div></div>`);
  find('seq-continue-batch').onclick = () => find('dialog').close();
  find('seq-confirm-end').onclick = () => {find('dialog').close(); finishBatch();};
 }
 function closeMenus() {
  find('seq-columns-menu').hidden = true;
  find('seq-filter-menu').open = false;
 }
 function showColumns(event) {
  closeMenus();
  const menu = find('seq-columns-menu');
  menu.innerHTML = '<strong>显示列</strong>' + columns.map(([key, label], index) => `<label><input type="checkbox" data-seq-show-column="${key}" ${local.hiddenColumns.has(key) ? '' : 'checked'} ${index < 2 ? 'disabled' : ''}>${label}${index < 2 ? '<small>固定</small>' : ''}</label>`).join('');
  menu.hidden = false;
  menu.style.left = Math.max(8, Math.min(event.clientX, innerWidth - menu.offsetWidth - 8)) + 'px';
  menu.style.top = Math.max(8, Math.min(event.clientY, innerHeight - menu.offsetHeight - 8)) + 'px';
 }
 function clearDisplay() {
  if (local.active || local.sending) return;
  local.displayCleared = true; local.query = ''; local.onlyErrors = false; local.highlighted = '';
  closeMenus(); render();
  toast('已清空显示，批次报告和下次发送值保留');
 }
 function demoScenario(scenario) {
  if (local.sending) return;
  resetBatch(); local.models.clear();
  points.filter(point => point.type === '遥测').forEach(point => local.analogNext.set(point.id, point.rcdNo + local.offset));
  local.scenario = scenario; local.active = !['ready', 'off', 'ended'].includes(scenario);
  state.running = local.active; sim.paused = false;
  state.results = []; report.task = null;
  services(!['off', 'offline'].includes(scenario));
  local.started = local.active || scenario === 'ended' ? new Date().toLocaleString('sv-SE') : '';
  if (['active', 'errors', 'offline', 'ended'].includes(scenario)) {
   [0, 1, 3].forEach(index => completePoint(points[index], true, true));
   completePoint(points[0], false, true);
   completePoint(points[12], local.analogNext.get('yc-0'), true);
   completePoint(points[13], local.analogNext.get('yc-1'), true);
  }
  if (scenario === 'errors') completePoint(points[18], local.analogNext.get('yc-6'), false, '模拟模型写入失败；下次发送值保持不变');
  local.ended = scenario === 'ended';
  setMessage(({ready: '待开始 · 开始批次后，双击主站点名发送', off: '待开始 · 请通过通道建立启动 61850 服务',
   active: '手动批次中 · 遥信与遥测共用本轮，可继续双击发送', errors: '有功功率写入失败 · 遥测下次发送值保持不变',
   offline: '61850 连接断开 · 批次保留，恢复后请手动重试', ended: '批次已结束 · 本地模型结果已保留，可查看演示报告',
   empty: '空批次已开始 · 结束时需确认取消，不生成报告'})[scenario] || '待开始', ['errors', 'offline'].includes(scenario) ? 'failed' : 'neutral');
  render(); syncReport(); if (!local.started) renderReport();
 }
 find('seq-start').onclick = startBatch;
 find('seq-end').onclick = () => requestFinish();
 find('seq-columns-menu').onchange = event => {
  const key = event.target.dataset.seqShowColumn; if (!key) return;
  if (event.target.checked) local.hiddenColumns.delete(key); else local.hiddenColumns.add(key);
  renderTable();
 };
 find('seq-types').onclick = event => {
  const button = event.target.closest('[data-seq-type]'); if (!button) return;
  if (local.type !== button.dataset.seqType) local.onlyErrors = false;
  local.type = button.dataset.seqType; local.highlighted = ''; render();
 };
 find('seq-search').oninput = event => {local.query = event.target.value; renderTable();};
 find('seq-only-errors').onchange = event => {local.onlyErrors = event.target.checked; render();};
 find('seq-clear-display').onclick = clearDisplay;
 find('seq-offset').onchange = event => {
  const value = Number(event.target.value);
  if (!event.target.value.trim() || !Number.isFinite(value) || Math.abs(value) > 1e30 || local.active) {
   event.target.value = String(local.offset); return setMessage('遥测偏移量需为有效有限数值，批次结束后可修改', 'failed');
  }
  local.offset = value;
  points.filter(point => point.type === '遥测').forEach(point => local.analogNext.set(point.id, point.rcdNo + value));
  note('遥测偏移量已设置为 ' + format(value) + ' · 仅此浏览器演示'); render();
 };
 find('seq-rows').ondblclick = event => {
  const button = event.target.closest('[data-seq-point]');
  if (button) sendPoint(points.find(point => point.id === button.dataset.seqPoint));
 };
 find('seq-rows').onkeydown = event => {
  if (event.key !== 'Enter') return;
  const button = event.target.closest('[data-seq-point]');
  if (button) {event.preventDefault(); sendPoint(points.find(point => point.id === button.dataset.seqPoint));}
 };
 find('seq-rows').onclick = event => {
  const row = event.target.closest('[data-seq-row]');
  if (row && !event.target.closest('select')) {
   local.highlighted = row.dataset.seqRow;
   find('seq-rows').querySelectorAll('tr').forEach(item => item.classList.toggle('seq-highlighted', item === row));
  }
 };
 find('seq-rows').onchange = event => {
  const id = event.target.dataset.seqChild; if (!id || local.sending) return;
  const point = points.find(item => item.id === id); point.choice = Number(event.target.value);
  note(point.name + ' · 子信号切换为 ' + point.children[point.choice].name); render();
 };
 find('seq-head').oncontextmenu = event => {event.preventDefault(); showColumns(event);};
 find('seq-help').onclick = () => modal('顺序转发 · 本页帮助', '<p>启动 61850 模拟服务后开始手动批次，双击主站点名逐点发送。遥信按实时模型值反向变位；遥测成功后递增偏移量，失败时保持下次发送值。</p><p>遥信与遥测共用一个批次。发送过程中保留互斥；断链后批次保留，恢复连接后由你重新发送。结束时检查未发送点和遥信单状态覆盖。</p><p>映射状态显示 RCD 与 SCD、子信号的关联情况，本地模型状态显示更新执行结果；不可执行原因说明行内问题。IED、Reference、时间默认隐藏，右键表头调整显示列。子信号可直接选择；前两列固定。通道设置通过顶部“通道建立”进入，结束后可通过底部报告按钮或顶部“查看报告”查看记录。</p><p class="muted">本页为浏览器评审原型，使用演示数据，不连接真实设备；绿色成功仅表示本地模型更新，不代表外部系统验收通过。</p>');
 find('seq-report').onclick = () => {if (local.ended && attempted()) {syncReport(); navigate('report');}};
 document.addEventListener('click', event => {
  if (selected() && local.active && event.target.closest('[data-go="report"]')) {
   event.preventDefault(); event.stopImmediatePropagation();
   toast('请先结束手动批次，再查看批次报告');
  }
 }, true);
 document.addEventListener('click', event => {
  if (!event.target.closest('#seq-columns-menu')) find('seq-columns-menu').hidden = true;
  if (!event.target.closest('#seq-filter-menu')) find('seq-filter-menu').open = false;
 });
 document.addEventListener('keydown', event => {if (event.key === 'Escape') closeMenus();});
 document.addEventListener('prototype-connection-change', () => {
  if (!selected()) return;
  if (!state.server && local.active) {
   cancelSendingForDisconnect();
   setMessage('61850 连接断开 · 本批次保留，恢复后请重新双击发送', 'failed');
  }
  render(); syncReport();
 });
 document.addEventListener('prototype-navigation', render);
 addEventListener('resize', resizeWorkbench);
 find('mode').addEventListener('change', () => queueMicrotask(render));
 find('simulation-tabs').addEventListener('click', () => queueMicrotask(render));
 find('show-debug').addEventListener('change', () => queueMicrotask(render));
 const params = new URLSearchParams(location.search);
 if (params.get('preview') === 'sequence') {
  find('mode').value = '顺序转发'; find('mode').dispatchEvent(new Event('change', {bubbles: true}));
  const requested = params.get('scenario') || (params.get('services') === 'off' ? 'off' : 'ready');
  demoScenario(['ready', 'off', 'active', 'errors', 'offline', 'ended', 'empty'].includes(requested) ? requested : 'ready');
  navigate('simulation');
 }
 render();
})();
