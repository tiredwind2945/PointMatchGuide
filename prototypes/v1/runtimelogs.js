'use strict';
// Browser-only review model. None of these records come from the Qt log service.
(() => {
 const find = id => document.getElementById(id), h = escapeHtml;
 const dialog = find('runtime-logs'), records = [];
 const kindName = {all: '全部日志', system: '系统', packet: '通信报文', performance: '性能'};
 const modules = {'log.app': '应用', 'log.project': '工程', 'log.db': '数据库', 'log.import': '导入',
  'log.validate': '校验', 'log.comm': '通信', 'log.sim': '模拟', 'log.ptm': '对点',
  'log.file': '文件', 'log.user': '用户', default: '未分类',
  'log.performance.runtime': '运行性能', 'log.performance.runtime.summary': '运行性能',
  'powercomm.performance.iec61850': '协议性能'};
 const view = {kind: 'system', level: 'all', module: 'all', protocol: 'all', channel: 'all', direction: 'all', search: '', issues: false,
  paused: false, ceiling: Infinity, cutoff: 0, selected: null, follow: true, detailOpen: true, dropped: 0};
 const exporting = {mode: 'archive', files: [], selected: new Set(), rows: [], criteria: '', stale: false, origin: 'runtime-log-open-export'};
 let nextId = 1, demoIndex = 0;
 const today = new Date().toLocaleDateString('sv-SE');
 const timestamp = date => date.toLocaleString('sv-SE') + '.' + String(date.getMilliseconds()).padStart(3, '0');
 const moduleFor = category => category.includes('.packet.') ? '通信' : modules[category]
  || (category.startsWith('powercomm.comm') ? '通信' : '其他');
 function make(kind, level, category, text, extra = {}) {
  const id = nextId++, date = new Date(`${today}T10:24:00`);
  date.setMilliseconds(id * 851);
  return {id, kind, level, category, text, date: today, time: timestamp(date),
   module: moduleFor(category), source: kind === 'performance' ? '进程 / 主线程' : '500kV 示例变电站',
   scope: category === 'log.app' || category === 'log.user' || category === 'log.db' || category === 'default'
    || category.endsWith('runtime.summary') ? '全局' : kind === 'packet' ? '工程' : '全局 + 工程',
   protocol: '', raw: '', fields: [], metrics: [], ...extra};
 }
 function seed() {
  const system = [
   ['Info', 'log.app', 'PointMatchGuide Qt 6 启动 · 版本 1.2.0', {source: '应用入口'}],
   ['Info', 'log.user', '用户登录成功 · operator', {source: '用户会话'}],
   ['Info', 'log.db', '工程数据库打开成功 · project.db', {source: 'SQLite'}],
   ['Info', 'log.project', '打开工程 · 500kV 示例变电站'],
   ['Info', 'log.import', 'SCD 导入完成 · IED 36 · 点数 15362', {source: '示例变电站.scd'}],
   ['Info', 'log.import', 'RCD 导入完成 · 遥信 4028 · 遥测 389', {source: '示例远动配置.rcd'}],
   ['Info', 'log.import', '主站点表导入完成 · 4674 个点', {source: '示例站点表.xlsx'}],
   ['Warning', 'log.validate', '点名相似度偏低 · IOA 10021 · 相似度 72%', {source: '一致性校验', fields: [['IOA', '10021'], ['主站点名', '5011 开关合位'], ['RCD 点名', '5011 开关位置']]}],
   ['Info', 'log.validate', '静态校验完成 · 错误 0 · 警告 1', {source: '一致性校验'}],
   ['Info', 'log.comm', '104 链路建立 · STARTDT 确认', {source: '远动机 1 · 192.0.2.21:2404', protocol: '104'}],
   ['Info', 'log.comm', 'MMS 关联建立 · C_B5011X', {source: 'IED · C_B5011X', protocol: 'MMS'}],
   ['Info', 'log.sim', '模拟器准备就绪 · 12 个演示点', {source: '站内远动校核'}],
   ['Info', 'log.ptm', '开始对点 · 任务 PM-001 · 计划 12 个点', {source: '站内远动校核'}],
   ['Debug', 'log.ptm', '取点完成 · IOA 101 · 期望值 1', {source: '站内远动校核'}],
   ['Info', 'log.ptm', '点位判定通过 · IOA 101 · 5011 开关合位', {source: '站内远动校核'}],
   ['Info', 'log.file', '报告写入完成 · 演示报告.xlsx', {source: '报告导出'}],
   ['Warning', 'log.comm', 'TESTFR 响应超时 · 远动机 2 · 等待 15 秒', {source: '远动机 2 · 198.51.100.22:2404', protocol: '104'}],
   ['Error', 'default', '保存点位结果失败 · SQLite database is locked', {source: 'point_mapping'}],
   ['Error', 'log.ptm', '点位判定异常 · IOA 110 · 5011-2 刀闸位置', {source: '站内远动校核', fields: [['IOA', '110'], ['期望值', '1'], ['接收值', '0'], ['建议', '检查映射与远端点位后复测']]}]
  ];
  system.forEach(([level, category, text, extra]) => records.push(make('system', level, category, text, extra)));
  const packets = [
   ['104', 'TX', 'C_IC_NA_1 · 总召唤激活', '68 0E 00 00 00 00 64 01 06 00 01 00 00 00 00 14', '远动机 1 · 192.0.2.21:2404'],
   ['104', 'RX', 'C_IC_NA_1 · 总召唤激活确认', '68 0E 00 00 02 00 64 01 07 00 01 00 00 00 00 14', '远动机 1 · 192.0.2.21:2404'],
   ['104', 'RX', 'M_SP_NA_1 · 遥信 IOA 101 · 值 1', '68 0E 02 00 02 00 01 01 03 00 01 00 65 00 00 01', '远动机 1 · 192.0.2.21:2404'],
   ['MMS', 'RX', 'MMS confirmed-Request · 示例帧', '03 00 00 0E 02 F0 80 A0 05 02 01 01 A1 00', 'IED · C_B5011X'],
   ['MMS', 'TX', 'MMS confirmed-Response · 示例帧', '03 00 00 0E 02 F0 80 A1 05 02 01 01 A1 00', 'IED · C_B5011X'],
   ['SNTP/NTP', 'TX', 'SNTP 对时请求 · 48 字节', '23 00 06 EC 00 00 00 00 00 00 00 00 00 00 00 00 ' + '00 '.repeat(31) + '00', '对时服务器 · 192.0.2.100:123'],
   ['SNTP/NTP', 'RX', 'SNTP 对时响应 · 48 字节', '24 02 06 EC 00 00 00 00 00 00 00 00 00 00 00 00 ' + '00 '.repeat(31) + '00', '对时服务器 · 192.0.2.100:123']
  ];
  packets.forEach(([protocol, direction, text, raw, source]) => records.push(make('packet', 'Info',
   'powercomm.comm.packet.' + ({'104': '104', MMS: 'mms', 'SNTP/NTP': 'ntp'}[protocol]), text,
   {protocol, raw, source, direction, fields: [['方向', direction], ['字节数', String(raw.trim().split(/\s+/).length)], ['数据说明', '合成报文，仅供界面评审，不验证协议编码']]})));
  records.push(make('performance', 'Info', 'log.performance.runtime.summary', '运行汇总 · CPU 12.4% · 内存 286 MiB',
   {raw: JSON.stringify({event:'runtime_summary', process_cpu_percent:12.4, resident_bytes:299892736, uptime_ms:180000}, null, 2),
    metrics: [['CPU', '12.4%'], ['内存 RSS', '286 MiB'], ['运行时长', '3 min'], ['采样周期', '60 s']]}));
  records.push(make('performance', 'Info', 'powercomm.performance.iec61850', 'MMS 关联建立耗时 · C_B5011X · 18 ms',
   {protocol:'MMS', source:'IED · C_B5011X', raw: JSON.stringify({event:'association_connected', ied:'C_B5011X', duration_ms:18, active_associations:3}, null, 2),
    metrics: [['关联耗时', '18 ms'], ['当前关联', '3']]}));
  records.push(make('performance', 'Warning', 'log.performance.runtime', '主线程事件循环迟到 · 842 ms',
   {raw: JSON.stringify({event:'event_loop_stall', event_loop_lag_ms:842, process_cpu_percent:96.4, resident_bytes:734003200, uptime_ms:180000}, null, 2),
    metrics: [['事件循环迟到', '842 ms'], ['CPU', '96.4%'], ['内存 RSS', '700 MiB'], ['运行时长', '3 min']]}));
  records.push(make('system', 'Info', 'log.ptm', '对点完成 · 11 项通过 · 1 项异常 · 耗时 38 秒', {source:'站内远动校核'}));
 }
 function sessionRows() {
  const rows = records.filter(r => r.id > view.cutoff && r.id <= view.ceiling);
  const kept = []; view.dropped = 0;
  // Keep each category independently so packet traffic cannot evict system events.
  for (const kind of ['system','packet','performance']) {
   const category = rows.filter(row => row.kind === kind);
   if (view.kind === 'all' || view.kind === kind) view.dropped += Math.max(0, category.length - 2000);
   kept.push(...category.slice(-2000));
  }
  return kept.sort((a,b) => a.id - b.id);
 }
 function filtered() {
  return sessionRows().filter(r => (view.kind === 'all' || r.kind === view.kind)
   && (view.level === 'all' || r.level === view.level) && (view.module === 'all' || r.module === view.module)
   && (view.protocol === 'all' || r.protocol === view.protocol) && (!view.issues || ['Warning', 'Error'].includes(r.level))
   && (view.channel === 'all' || r.source === view.channel) && (view.direction === 'all' || r.direction === view.direction)
   && [r.text, r.category, r.module, r.source, r.raw, ...r.fields.flat()].join(' ').toLowerCase().includes(view.search.toLowerCase())).reverse();
 }
 const rowText = row => [row.time, row.level, kindName[row.kind], row.category, row.source, row.direction,
  row.kind === 'packet' ? packetBytes(row) + ' B' : '', row.text, row.raw].filter(Boolean).join('\t');
 const byteSize = text => new TextEncoder().encode(text).length;
 const sizeText = bytes => bytes < 1024 ? bytes + ' B' : (bytes / 1024).toFixed(1) + ' KB';
 const packetBytes = row => row.kind === 'packet' && row.raw ? row.raw.trim().split(/\s+/).length : '—';
 const directionText = row => ({TX:'发送 TX', RX:'接收 RX'}[row.direction] || '—');
 function feedback(text) { find('runtime-log-feedback').textContent = text; }
 function detail(row) {
  const element = find('runtime-log-detail');
  if (!row) { element.dataset.record = ''; element.innerHTML = '<h3>日志详情</h3><p class="muted">选择一条记录，查看完整内容与来源。</p>'; return; }
  if (element.dataset.record === String(row.id)) return;
  element.dataset.record = String(row.id); element.scrollTop = 0;
  const fieldList = fields => `<dl>${fields.map(([k,v]) => `<div><dt>${h(k)}</dt><dd>${h(v)}</dd></div>`).join('')}</dl>`;
  const fields = [['时间', row.time], ['分类', row.category], ['来源', row.source], ['范围', row.scope]];
  element.innerHTML = `<div class="runtime-log-detail-heading"><small>${kindName[row.kind]}详情</small><button id="runtime-log-copy-record">复制此条</button></div><h3>${row.kind === 'system' ? '完整内容' : h(row.text)}</h3>`
   + (row.kind === 'packet' ? `<p class="runtime-log-packet-facts"><span class="runtime-tag ${['TX','RX'].includes(row.direction) ? row.direction.toLowerCase() : ''}">${directionText(row)}</span><b>${h(row.protocol)}</b><span>${packetBytes(row)} 字节</span></p>` : '')
   + (row.kind === 'system' ? `<pre class="runtime-full-text">${h(row.text)}</pre>${fieldList(row.fields)}` : '')
   + (row.metrics.length ? `<div class="runtime-log-metrics">${row.metrics.map(([k,v]) => `<div><small>${h(k)}</small><b>${h(v)}</b></div>`).join('')}</div>` : '')
   + (row.raw ? `<p class="runtime-log-raw-heading">${row.kind === 'packet' ? '完整报文 · HEX' : '原始性能记录 · JSON'}</p><pre>${h(row.raw)}</pre>` : '')
   + `<details class="runtime-log-metadata"><summary>来源与附加信息</summary>${fieldList([...fields, ...(row.kind === 'system' ? [] : row.fields)])}</details>`;
  find('runtime-log-copy-record').onclick = () => copy(rowText(row), '已复制此条完整日志。');
 }
 function configureFilters(all) {
  const packet = view.kind === 'packet';
  find('runtime-log-level').hidden = packet; find('runtime-log-module').hidden = packet;
  find('runtime-log-issues-label').hidden = packet;
  find('runtime-log-protocol').hidden = !packet && view.kind !== 'all';
  find('runtime-log-channel').hidden = !packet; find('runtime-log-direction').hidden = !packet;
  const options = (id, values, label, key) => {
   if (!values.includes(view[key])) view[key] = 'all';
   find(id).innerHTML = `<option value="all">${label}</option>` + values.map(value => `<option>${h(value)}</option>`).join('');
   find(id).value = view[key];
  };
  options('runtime-log-module', [...new Set(all.filter(row => view.kind === 'all' || row.kind === view.kind).map(row => row.module))], '全部模块', 'module');
  options('runtime-log-channel', [...new Set(all.filter(row => row.kind === 'packet' && (view.protocol === 'all' || row.protocol === view.protocol)).map(row => row.source))], '全部通道', 'channel');
  find('runtime-log-search').placeholder = packet ? '搜索报文、HEX、IOA 或 IED' : view.kind === 'performance' ? '搜索指标、事件或 IED' : '搜索内容、模块或来源';
 }
 function tableRows(rows) {
  const heads = view.kind === 'packet' ? [['记录时间','runtime-time'],['协议','runtime-protocol'],['通道 / 端点','runtime-channel'],['方向','runtime-direction'],['字节数','runtime-bytes'],['报文摘要','']]
   : view.kind === 'performance' ? [['记录时间','runtime-time'],['级别','runtime-level'],['来源','runtime-source'],['性能事件',''],['关键指标','runtime-metric-column']]
   : view.kind === 'system' ? [['记录时间','runtime-time'],['级别','runtime-level'],['模块','runtime-module'],['来源','runtime-source'],['内容','']]
   : [['记录时间','runtime-time'],['级别','runtime-level'],['类型','runtime-kind'],['模块 / 来源','runtime-source'],['内容','']];
  find('runtime-log-table').dataset.kind = view.kind;
  find('runtime-log-columns').innerHTML = heads.map(([,cls]) => `<col class="${cls}">`).join('');
  find('runtime-log-head').innerHTML = '<tr>' + heads.map(([label]) => `<th scope="col">${label}</th>`).join('') + '</tr>';
  find('runtime-log-rows').innerHTML = rows.map(r => {
   const message = text => `<button class="runtime-log-message" data-runtime-select="${r.id}" aria-pressed="${r.id === view.selected}" aria-label="${h(r.text)}" title="${h(r.text)}">${h(text)}</button>`;
   const level = `<span class="runtime-tag ${r.level.toLowerCase()}">${r.level}</span>`;
   const cells = view.kind === 'packet' ? [h(r.time.slice(11)), `<span class="runtime-tag packet">${h(r.protocol)}</span>`, `<span class="runtime-channel-text" title="${h(r.source)}">${h(r.source)}</span>`, `<span class="runtime-tag ${['TX','RX'].includes(r.direction) ? r.direction.toLowerCase() : ''}">${directionText(r)}</span>`, packetBytes(r), message(r.text)]
    : view.kind === 'performance' ? [h(r.time.slice(11)), level, h(r.module) + `<small title="${h(r.source)}">${h(r.source)}</small>`, message(r.text.split(' · ')[0]), r.metrics.slice(0,2).map(([k,v]) => `<span class="runtime-metric-value">${h(k)} <b>${h(v)}</b></span>`).join('') || '—']
    : view.kind === 'system' ? [h(r.time.slice(11)), level, h(r.module), `<span class="runtime-channel-text" title="${h(r.source)}">${h(r.source)}</span>`, message(r.text)]
    : [h(r.time.slice(11)), level, `<span class="runtime-tag ${r.kind}">${kindName[r.kind]}</span>`, h(r.module) + `<small title="${h(r.source)}">${h(r.source)}</small>`, message(r.text)];
   return `<tr class="${r.id === view.selected ? 'selected' : ''}" data-runtime-record="${r.id}">${cells.map(cell => `<td>${cell}</td>`).join('')}</tr>`;
  }).join('') || `<tr><td colspan="${heads.length}" class="runtime-log-empty"><strong>${sessionRows().length ? '没有符合条件的日志' : '当前视图暂无日志'}</strong>尝试重置筛选或追加演示日志，归档内容仍可导出。<p><button id="runtime-log-empty-reset">重置筛选</button></p></td></tr>`;
 }
 function render() {
  const all = sessionRows(); configureFilters(all);
  const rows = filtered(), available = all.filter(row => view.kind === 'all' || row.kind === view.kind);
  if (!rows.some(r => r.id === view.selected)) view.selected = rows[0]?.id ?? null;
  const pending = records.filter(r => r.id > view.ceiling && r.id > view.cutoff).length;
  document.querySelectorAll('[data-runtime-kind]').forEach(b => {
   b.setAttribute('aria-selected', String(b.dataset.runtimeKind === view.kind));
   b.querySelector('span').textContent = all.filter(r => b.dataset.runtimeKind === 'all' || r.kind === b.dataset.runtimeKind).length;
   b.tabIndex = b.dataset.runtimeKind === view.kind ? 0 : -1;
   b.id = 'runtime-log-tab-' + b.dataset.runtimeKind;
  });
  find('runtime-log-workspace').setAttribute('aria-labelledby', 'runtime-log-tab-' + view.kind);
  const issues = available.filter(r => ['Warning','Error'].includes(r.level)).length;
  find('runtime-log-alert').textContent = issues + ' 条警告 / 错误';
  find('runtime-log-alert').hidden = !issues;
  find('runtime-log-count').textContent = `${kindName[view.kind]} · 显示 ${rows.length} / ${available.length} 条` + (view.dropped ? ` · 已淘汰 ${view.dropped} 条` : '');
  find('runtime-log-live').textContent = !find('runtime-log-export').hidden ? (exporting.mode === 'archive' ? '归档文件 · ZIP' : '筛选快照 · CSV') : view.paused ? `已暂停刷新${pending ? ' · ' + pending + ' 条待刷新' : ''}` : view.follow ? '实时刷新 · 跟随最新' : view.selected ? '实时接收 · 已固定选中记录' : '实时接收 · 未跟随最新';
  find('runtime-log-live').classList.toggle('paused', view.paused);
  find('runtime-log-pause').textContent = view.paused ? '继续刷新' : '暂停刷新';
  find('runtime-log-pause').setAttribute('aria-pressed', String(view.paused));
  find('runtime-log-copy').disabled = !rows.length;
  find('runtime-log-clear').disabled = !all.length && !pending;
  find('runtime-log-export-filtered').textContent = `导出当前筛选（${rows.length} 条）`;
  find('runtime-log-export-filtered').disabled = !rows.length;
  find('runtime-log-detail-toggle').textContent = view.detailOpen ? '收起详情' : '展开详情';
  find('runtime-log-detail-toggle').setAttribute('aria-expanded', String(view.detailOpen));
  find('runtime-log-detail').hidden = !view.detailOpen;
  find('runtime-log-workspace').classList.toggle('detail-collapsed', !view.detailOpen);
  tableRows(rows);
  const reset = find('runtime-log-empty-reset'); if (reset) reset.onclick = resetFilters;
  detail(rows.find(r => r.id === view.selected));
 }
 async function copy(text, success) {
  try { await navigator.clipboard.writeText(text); feedback(success); }
  catch { feedback('浏览器未允许复制，可在详情中选中文字手动复制。'); }
 }
 function append(row) {
  records.push(row);
  if (view.follow && !view.paused) { view.selected = filtered()[0]?.id ?? null; find('runtime-log-table-wrap').scrollTop = 0; }
  render();
 }
 function resetFilters() {
  Object.assign(view, {level:'all', module:'all', protocol:'all', channel:'all', direction:'all', search:'', issues:false});
  ['level','module','protocol','channel','direction'].forEach(key => find('runtime-log-' + key).value = 'all');
  find('runtime-log-search').value = ''; find('runtime-log-issues').checked = false; feedback(''); render();
 }
 function open() { if (!dialog.open) dialog.showModal(); render(); }
 function close() { dialog.close(); }
 function back() { find('runtime-log-browse').hidden = false; find('runtime-log-export').hidden = true; find('runtime-log-open-export').hidden = false; find('runtime-log-export-filtered').hidden = false; render(); if (dialog.open) find(exporting.origin).focus(); }
 function download(blob, filename) {
  const url = URL.createObjectURL(blob), link = document.createElement('a');
  link.href = url; link.download = filename; link.click(); setTimeout(() => URL.revokeObjectURL(url), 1000);
 }
 function archiveFiles() {
  const from = find('runtime-export-from').value, to = find('runtime-export-to').value;
  const scopes = ['global','project'].filter(scope => find('runtime-export-' + scope).checked), groups = new Map();
  for (const row of records.filter(r => r.date >= from && r.date <= to)) {
   const locations = row.scope === '全局' ? ['global'] : row.scope === '工程' ? ['project'] : ['global','project'];
   for (const location of locations.filter(scope => scopes.includes(scope))) {
    const folder = {system:'system', packet:'communication', performance:'performance'}[row.kind];
    const suffix = row.kind === 'packet' ? '_' + ({'104':'104', MMS:'mms', 'SNTP/NTP':'ntp'}[row.protocol] || 'other') : '';
    const path = `${location}/${folder}/${row.date.replaceAll('-','')}${suffix}.log`;
    if (!groups.has(path)) groups.set(path, {path, kind:row.kind, rows:[]});
    groups.get(path).rows.push(row);
   }
  }
  return [...groups.values()].map(file => ({...file, text:'演示日志（非真实工程日志）\n'
   + file.rows.map(row => rowText(row).replace(/\r?\n/g, ' ')).join('\n') + '\n'}));
 }
 function invalidDate() {
  const from = find('runtime-export-from').value, to = find('runtime-export-to').value;
  return !from || !to || from > to;
 }
 function exportStatus(text, success = false) {
  find('runtime-export-status').textContent = text;
  find('runtime-export-status').style.color = success ? 'var(--green)' : 'var(--red)';
 }
 function refreshFiles() {
  exporting.files = []; exporting.selected.clear(); exporting.stale = false;
  exportStatus(invalidDate() ? '开始日期不能晚于结束日期，且日期不能为空。' : '');
  if (!invalidDate()) exporting.files = archiveFiles();
  exporting.files.forEach(file => exporting.selected.add(file.path));
  renderExport();
 }
 function renderExport() {
  const archive = exporting.mode === 'archive';
  find('runtime-export-title').textContent = archive ? '打包日志文件 · ZIP' : '导出当前筛选 · CSV';
  find('runtime-export-description').textContent = archive ? '按日期与范围选择归档文件' : '核对筛选条件与记录数后保存';
  find('runtime-export-archive').hidden = !archive; find('runtime-export-filtered').hidden = archive;
  find('runtime-export-file-count').textContent = exporting.files.length + ' 个文件';
  find('runtime-export-files').innerHTML = exporting.files.map(file => `<tr><td><input type="checkbox" data-runtime-file="${h(file.path)}" ${exporting.selected.has(file.path) ? 'checked' : ''} aria-label="选择 ${h(file.path)}"></td><td>${h(file.path)}</td><td><span class="runtime-tag ${file.kind}">${kindName[file.kind]}</span></td><td>${file.rows.length} 条</td><td>${sizeText(byteSize(file.text))}</td></tr>`).join('')
   || `<tr><td colspan="5" class="runtime-log-empty">${exporting.stale ? '日期或范围已改变，请刷新文件。' : invalidDate() ? '请设置有效的日期范围。' : '此日期和范围内没有演示日志文件。'}</td></tr>`;
  const selected = exporting.files.filter(file => exporting.selected.has(file.path));
  find('runtime-export-all').checked = selected.length > 0 && selected.length === exporting.files.length;
  find('runtime-export-all').indeterminate = selected.length > 0 && selected.length < exporting.files.length;
  find('runtime-export-all').disabled = !exporting.files.length;
  find('runtime-export-filter-description').textContent = exporting.criteria;
  find('runtime-export-row-count').textContent = exporting.rows.length + ' 条';
  find('runtime-export-preview-rows').innerHTML = exporting.rows.slice(0,5).map(row => `<tr><td>${h(row.time.slice(11))}</td><td>${kindName[row.kind]}</td><td class="runtime-export-preview-text">${h(row.text)}</td></tr>`).join('');
  find('runtime-export-selection').textContent = archive ? `已选择 ${selected.length} 个文件 · ${sizeText(selected.reduce((sum,file) => sum + byteSize(file.text),0))}` : `导出 ${exporting.rows.length} 条记录 · CSV`;
  find('runtime-export-save').textContent = archive ? '保存 ZIP' : '保存 CSV';
  find('runtime-export-save').disabled = archive ? !selected.length || exporting.stale : !exporting.rows.length;
 }
 function openExport(mode = 'archive') {
  exporting.mode = mode; exporting.origin = mode === 'archive' ? 'runtime-log-open-export' : 'runtime-log-export-filtered';
  open(); exporting.rows = filtered().map(row => ({...row}));
  exporting.criteria = [kindName[view.kind], view.level !== 'all' ? view.level : '', view.module !== 'all' ? view.module : '',
   view.protocol !== 'all' ? view.protocol : '', view.channel !== 'all' ? view.channel : '', view.direction !== 'all' ? directionText({direction:view.direction}) : '', view.issues ? '仅警告 / 错误' : '', view.search ? `关键词「${view.search}」` : ''].filter(Boolean).join(' · ');
  find('runtime-log-browse').hidden = true; find('runtime-log-export').hidden = false; find('runtime-log-open-export').hidden = true; find('runtime-log-export-filtered').hidden = true;
  refreshFiles();
  render();
  find('runtime-export-back').focus();
 }
 seed();
 find('runtime-log-session-date').textContent = today;
 find('runtime-export-from').value = today; find('runtime-export-to').value = today;
 find('logs').onclick = open; find('logs').title = '运行日志'; find('logs').setAttribute('aria-label','运行日志');
 find('logs').setAttribute('aria-controls','runtime-logs');
 find('runtime-log-close').onclick = close;
 find('runtime-log-open-export').onclick = () => openExport('archive');
 find('runtime-log-export-filtered').onclick = () => openExport('filtered');
 find('runtime-export-back').onclick = back; find('runtime-export-cancel').onclick = back;
 dialog.addEventListener('close', () => { back(); find('logs').focus(); });
 document.querySelectorAll('[data-runtime-kind]').forEach(button => {
  button.onclick = () => {
   view.kind = button.dataset.runtimeKind; view.selected = null;
   if (view.kind === 'packet') { view.level = 'all'; view.module = 'all'; view.issues = false; find('runtime-log-level').value = 'all'; find('runtime-log-issues').checked = false; }
   if (view.kind !== 'packet') { view.channel = 'all'; view.direction = 'all'; find('runtime-log-direction').value = 'all'; }
   if (['system','performance'].includes(view.kind)) { view.protocol = 'all'; find('runtime-log-protocol').value = 'all'; }
   feedback(''); render();
  };
  button.onkeydown = e => {
   if (!['ArrowLeft','ArrowRight','Home','End'].includes(e.key)) return;
   e.preventDefault(); const tabs = [...document.querySelectorAll('[data-runtime-kind]')], index = tabs.indexOf(button);
   const target = tabs[e.key === 'Home' ? 0 : e.key === 'End' ? tabs.length - 1 : (index + (e.key === 'ArrowRight' ? 1 : -1) + tabs.length) % tabs.length];
   target.click(); target.focus();
  };
 });
 ['level','module','protocol','channel','direction'].forEach(key => find('runtime-log-' + key).onchange = e => { view[key] = e.target.value; feedback(''); render(); });
 find('runtime-log-search').oninput = e => { view.search = e.target.value; feedback(''); render(); };
 find('runtime-log-issues').onchange = e => { view.issues = e.target.checked; feedback(''); render(); };
 find('runtime-log-reset').onclick = resetFilters;
 find('runtime-log-detail-toggle').onclick = () => { view.detailOpen = !view.detailOpen; render(); };
 find('runtime-log-follow').onchange = e => { view.follow = e.target.checked; if (view.follow) { view.selected = filtered()[0]?.id ?? null; find('runtime-log-table-wrap').scrollTop = 0; render(); } };
 find('runtime-log-rows').onclick = e => {
  const row = e.target.closest('[data-runtime-record]'); if (!row) return;
  view.selected = Number(row.dataset.runtimeRecord); view.follow = false; view.detailOpen = true; find('runtime-log-follow').checked = false;
  feedback('已固定选中记录；勾选“跟随最新”可恢复自动查看。'); render();
  find('runtime-log-rows').querySelector(`[data-runtime-select="${view.selected}"]`).focus();
 };
 find('runtime-log-pause').onclick = () => {
  view.paused = !view.paused; view.ceiling = view.paused ? nextId - 1 : Infinity;
  feedback(view.paused ? '已暂停列表刷新，新记录仍会保留；继续刷新后显示。' : '已恢复刷新。'); render();
 };
 find('runtime-log-copy').onclick = () => { find('runtime-log-more').open = false; copy(filtered().map(rowText).join('\n'), '已复制当前筛选的完整日志。'); };
 find('runtime-log-clear').onclick = () => { find('runtime-log-more').open = false; view.cutoff = nextId - 1; view.selected = null; feedback('已清空当前视图，归档仍保留这些演示记录。'); render(); };
 document.addEventListener('click', e => { if (!find('runtime-log-more').contains(e.target)) find('runtime-log-more').open = false; });
 find('runtime-log-more').onkeydown = e => {
  if (e.key === 'Escape' && find('runtime-log-more').open) { e.preventDefault(); e.stopPropagation(); find('runtime-log-more').open = false; find('runtime-log-more').querySelector('summary').focus(); }
 };
 find('runtime-log-demo').onclick = () => {
  const kind = view.kind === 'all' ? ['system','packet','performance'][demoIndex++ % 3] : view.kind;
  const now = new Date(), level = view.issues ? 'Warning' : view.level === 'all' ? 'Info' : view.level;
  const extra = {time: timestamp(now), date: now.toLocaleDateString('sv-SE')};
  if (kind === 'system') append(make(kind, level, 'log.comm', '新增演示事件 · 收到遥信变位 · IOA 102', {source:'远动机 1', protocol:'104', ...extra}));
  if (kind === 'packet') append(make(kind, level, 'powercomm.comm.packet.104', 'M_SP_NA_1 · 遥信 IOA 102 · 值 1',
   {source:'远动机 1', protocol:'104', direction:'RX', raw:'68 0E 04 00 02 00 01 01 03 00 01 00 66 00 00 01', ...extra}));
  if (kind === 'performance') append(make(kind, level, 'log.performance.runtime.summary', '新增运行汇总 · CPU 16.8% · 内存 288 MiB',
   {raw:'{"event":"runtime_summary","process_cpu_percent":16.8,"resident_bytes":301989888}', metrics:[['CPU','16.8%'],['内存 RSS','288 MiB']], ...extra}));
  feedback(view.paused ? '已追加演示记录，继续刷新后显示。' : '已追加演示记录；如未显示，请检查筛选条件。');
 };
 for (const id of ['from','to','global','project']) find('runtime-export-' + id).addEventListener('change', () => {
  exporting.files = []; exporting.selected.clear(); exporting.stale = true;
  exportStatus(invalidDate() ? '开始日期不能晚于结束日期，且日期不能为空。' : '日期或范围已改变，请刷新文件。'); renderExport();
 });
 find('runtime-export-refresh').onclick = refreshFiles;
 find('runtime-export-files').onchange = e => {
  if (!e.target.dataset.runtimeFile) return;
  e.target.checked ? exporting.selected.add(e.target.dataset.runtimeFile) : exporting.selected.delete(e.target.dataset.runtimeFile); renderExport();
 };
 find('runtime-export-all').onchange = e => { exporting.selected = new Set(e.target.checked ? exporting.files.map(file => file.path) : []); renderExport(); };
 find('runtime-export-save').onclick = () => {
  if (find('runtime-export-save').disabled) return;
  if (exporting.mode === 'archive') {
   const files = exporting.files.filter(file => exporting.selected.has(file.path));
   download(prototypeLogZip(files), `PointMatchGuide-演示日志-${find('runtime-export-from').value}.zip`);
   exportStatus(`已保存演示 ZIP · ${files.length} 个日志文件。`, true);
  } else {
   const cell = value => '"' + String(value ?? '').replace(/^[=+@-]/, '\t$&').replaceAll('"','""') + '"';
   const data = [['时间','级别','类型','模块','来源','收发方向','字节数','完整内容'], ...exporting.rows.map(row => [row.time,row.level,kindName[row.kind],row.category,row.source,row.direction || '',row.kind === 'packet' ? packetBytes(row) : '',row.text + (row.raw ? '\n' + row.raw : '')])];
   download(new Blob(['\uFEFF' + data.map(row => row.map(cell).join(',')).join('\r\n')], {type:'text/csv;charset=utf-8'}), 'PointMatchGuide-演示日志-筛选结果.csv');
   exportStatus(`已保存演示 CSV · ${exporting.rows.length} 条记录。`, true);
  }
 };
 document.addEventListener('prototype-operation-log', e => {
  const now = new Date(); append(make('system', 'Info', e.detail.category || 'log.sim', e.detail.text,
   {time:timestamp(now), date:now.toLocaleDateString('sv-SE'), source:state.tab}));
 });
 document.addEventListener('prototype-communication-log', e => {
  const row = e.detail, now = new Date();
  // Connection changes already enter through the operation log above.
  if (row.category === '连接状态') return;
  const kind = row.kind === 'frames' ? 'packet' : 'system';
  append(make(kind, {info:'Info', warning:'Warning', error:'Error'}[row.severity] || 'Info',
   kind === 'packet' ? 'powercomm.comm.packet.' + (row.protocol === 'IEC104' ? '104' : 'mms') : 'log.comm', row.summary,
   {protocol:row.protocol === 'IEC104' ? '104' : 'MMS', source:row.channel + ' · ' + row.endpoint,
    time:timestamp(now), date:now.toLocaleDateString('sv-SE'), raw:row.raw, fields:row.fields, direction:row.direction}));
 });
 // The existing Help entry opens the same export workspace.
 document.addEventListener('prototype-open-log-export', () => openExport('archive'));
 render();
 const preview = new URLSearchParams(location.search).get('preview');
 if (preview === 'logs') open();
 if (preview === 'logexport') openExport();
})();
