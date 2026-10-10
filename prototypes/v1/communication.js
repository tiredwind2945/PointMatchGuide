'use strict';
// Synthetic review records only. Kept separate from task results and operation logs.
(() => {
 const find = id => document.getElementById(id);
 const modes = {
  '站内远动校核': ['IEC104', 'IEC61850'],
  '主站模拟预验收': ['IEC104'],
  '主厂站自动对点': ['IEC61850'],
  '顺序转发': ['IEC61850']
 };
 const view = {mode: find('mode').value, tab: 'events', open: false, large: false,
  paused: false, protocol: 'all', channel: 'all', severity: 'all', search: '',
  selected: null, related: null, nextId: 1, feedback: ''};
 const records = [];
 const pending = [];
 const levelName = {info: '信息', warning: '警告', error: '错误'};
 const protocolName = p => p === 'IEC104' ? '104' : '61850 MMS';
 const h = escapeHtml;
 function configuredEndpoint(protocol, channel) {
  if (protocol === 'IEC104') {
   const index = Number(channel.match(/\d+$/)?.[0] || 1) - 1;
   return `${state.channels[index]?.ip || '未配置地址'}:${find('port104').value}`;
  }
  const ied = state.ieds.find(i => channel === `IED · ${i.name}`);
  return `${state.receivers[0]?.ip || '未配置接收方'} → ${ied?.name || '未选择 IED'} (${ied?.ip || '未配置地址'}:${find('mms-port').value})`;
 }
 function record(mode, protocol, channel, kind, summary, extra = {}) {
  const id = view.nextId++;
  return {id, mode, protocol, channel, kind, summary, severity: 'info', category: '协议事件',
   time: `10:24:${String(10 + id % 40).padStart(2, '0')}.${String(id * 37 % 1000).padStart(3, '0')}`,
   session: `${protocol === 'IEC104' ? 'A' : 'B'}-${channel.replace(/[^0-9]/g, '') || '1'} / 会话 01`,
   endpoint: protocol === 'IEC104' ? `192.0.2.${20 + Number(channel.slice(-1))}:2404` : '192.0.2.21 → C_B5011X:102',
   detail: '', correlation: '', direction: '', raw: '', fields: [], ...extra};
 }
 function seed(mode) {
  if (modes[mode].includes('IEC104')) {
   const correlation = `${mode}/A1/GI01`;
   records.push(record(mode, 'IEC104', '远动机 1', 'events', 'STARTDT 握手完成，开始数据传输', {category: '链路状态', detail: '收到远端 STARTDT 确认，104 链路进入数据传输状态。'}));
   records.push(record(mode, 'IEC104', '远动机 1', 'events', '总召唤收到肯定确认', {category: '总召唤', correlation, detail: '远端已确认总召请求；尚需等待总召结束。协议确认不代表逐点验收通过。', fields: [['公共地址', '1'], ['QOI', '20 · 站总召唤'], ['关联交换', 'GI01']]}));
   records.push(record(mode, 'IEC104', '远动机 1', 'frames', 'C_IC_NA_1 · 总召唤激活', {direction: 'TX', correlation, raw: '68 0E 00 00 00 00 64 01 06 00 01 00 00 00 00 14', fields: [['帧格式', 'I 格式'], ['类型标识', '100 · C_IC_NA_1'], ['传送原因', '6 · 激活'], ['公共地址', '1'], ['IOA / QOI', '0 / 20']]}));
   records.push(record(mode, 'IEC104', '远动机 1', 'frames', 'C_IC_NA_1 · 总召唤激活确认', {direction: 'RX', correlation, raw: '68 0E 00 00 02 00 64 01 07 00 01 00 00 00 00 14', fields: [['帧格式', 'I 格式'], ['类型标识', '100 · C_IC_NA_1'], ['传送原因', '7 · 激活确认'], ['公共地址', '1'], ['IOA / QOI', '0 / 20']]}));
   records.push(record(mode, 'IEC104', '远动机 2', 'events', 'TESTFR 响应超时，请检查链路', {severity: 'warning', category: '链路诊断', detail: '演示远动机 2 在等待窗口内没有返回 TESTFR 确认。此事件不改变当前控制通道，也不自动切换远动机。'}));
   records.push(record(mode, 'IEC104', '远动机 1', 'events', '收到遥信变位 · IOA 101 · 5011 开关合位', {category: '数据接收', detail: '接收值为 1，品质有效。通信监视用于核对来源和时序，验收结论仍由所属模式记录。', fields: [['IOA', '101'], ['值 / 品质', '1 / 有效']]}));
   if (mode === '主站模拟预验收') {
    for (const channel of [3, 4]) records.push(record(mode, 'IEC104', `远动机 ${channel}`, 'events', `远动机 ${channel} 数据传输就绪`, {category: '链路状态', detail: '四路监视来源独立；选择日志通道仅筛选视图，不切换命令发送通道。'}));
   }
  }
  if (modes[mode].includes('IEC61850')) {
   records.push(record(mode, 'IEC61850', 'IED · C_B5011X', 'events', 'MMS 关联建立 · 远动机 1 接入', {category: '关联状态', detail: '接收方 192.0.2.21 与模拟 IED 建立 MMS 关联。此处展示服务端会话事件。'}));
   records.push(record(mode, 'IEC61850', 'IED · C_B5011X', 'events', '报告控制块使能 · brcb01', {category: '报告控制', detail: '接收方使能报告控制块；后续模型点变化可触发报告发送。', fields: [['IED', 'C_B5011X'], ['报告控制块', 'LD0/LLN0.brcb01']]}));
   records.push(record(mode, 'IEC61850', 'IED · C_B5011X', 'events', '模型点更新完成 · 5011 开关合位', {category: '模型更新', detail: '本地模型更新为 1；记录更新动作，不据此推断远端已接收。', fields: [['Reference', 'C_B5011X/LD0/GGIO1.Ind2.stVal'], ['更新值', '1']]}));
   if (mode !== '站内远动校核') records.push(record(mode, 'IEC61850', 'IED · C_G4500X', 'events', '接收方关联断开 · 请检查连接', {severity: 'warning', category: '关联状态', endpoint: '192.0.2.21 → C_G4500X:102', detail: '此为断线场景演示，保留此前事件供排查。当前模式不启用本机 104 主站。'}));
  }
 }
 Object.keys(modes).forEach(seed);
 const current = () => records.filter(r => r.mode === view.mode);
 function filtered() {
  return current().filter(r => r.kind === view.tab && (view.protocol === 'all' || r.protocol === view.protocol)
   && (view.channel === 'all' || r.channel === view.channel)
   && (view.tab === 'frames' || view.severity === 'all' || r.severity === view.severity)
   && (!view.related || r.correlation === view.related)
   && [r.summary, r.detail, r.channel, r.protocol, r.raw, ...r.fields.flat()].join(' ').toLowerCase().includes(view.search.toLowerCase()));
 }
 function updateOptions() {
  find('communication-protocol').innerHTML = '<option value="all">全部协议</option>' + modes[view.mode].map(p => `<option value="${p}">${protocolName(p)}</option>`).join('');
  find('communication-protocol').value = view.protocol;
  const channels = [...new Set(current().filter(r => view.protocol === 'all' || r.protocol === view.protocol).map(r => r.channel))];
  if (!channels.includes(view.channel)) view.channel = 'all';
  find('communication-channel').innerHTML = '<option value="all">全部通道 / IED</option>' + channels.map(c => `<option>${h(c)}</option>`).join('');
  find('communication-channel').value = view.channel;
 }
 function open(value) {
  view.open = value;
  if (!value) view.large = false;
  document.body.classList.toggle('communication-expanded', value);
  document.body.classList.toggle('communication-maximized', view.large);
  find('communication-body').hidden = !value;
  for (const id of ['communication-open', 'communication-collapse']) find(id).setAttribute('aria-expanded', String(value));
  find('communication-collapse').textContent = value ? '收起' : '展开';
  find('communication-size').textContent = view.large ? '还原' : '放大';
  find('communication-size').setAttribute('aria-pressed', String(view.large));
 }
 function detail(row) {
  const element = find('communication-detail');
  if (!row) { element.innerHTML = '<div class="communication-empty"><strong>选择记录查看详情</strong><p>事件与报文保留各自的通道和会话来源。</p></div>'; return; }
  const fields = [['来源模式', row.mode], ['通道 / 会话', `${row.channel} · ${row.session}`], ['端点', row.endpoint], ...row.fields];
  element.innerHTML = `<small>${row.kind === 'events' ? '事件详情' : '报文详情'} · 演示记录</small><h3>${h(row.summary)}</h3>${row.detail ? `<p>${h(row.detail)}</p>` : ''}${row.kind === 'events' && row.correlation ? '<button id="communication-show-related">查看关联报文</button>' : ''}<dl>${fields.map(([key, value]) => `<div><dt>${h(key)}</dt><dd>${h(value)}</dd></div>`).join('')}</dl>${row.raw ? `<small>原始 APDU · ${row.raw.split(' ').length} 字节</small><pre>${h(row.raw)}</pre>` : ''}`;
  const button = find('communication-show-related');
  if (button) button.onclick = () => {
   view.related = row.correlation; view.tab = 'frames'; view.selected = null;
   view.protocol = row.protocol; view.channel = row.channel; view.search = ''; find('communication-search').value = '';
   updateOptions(); render();
  };
 }
 function render() {
  const rows = filtered(), all = current();
  if (!rows.some(r => r.id === view.selected)) view.selected = rows[0]?.id ?? null;
  const pendingCount = pending.filter(r => r.mode === view.mode).length;
  find('communication-context').textContent = `${view.mode} · ${modes[view.mode].map(protocolName).join(' + ')}`;
  find('communication-events-count').textContent = all.filter(r => r.kind === 'events').length;
  find('communication-frames-count').textContent = all.filter(r => r.kind === 'frames').length;
  const warnings = all.filter(r => r.kind === 'events' && r.severity !== 'info').length;
  find('communication-alerts').textContent = warnings;
  find('communication-alerts').hidden = !warnings;
  find('communication-pause').textContent = view.paused ? `继续刷新${pendingCount ? `（${pendingCount}）` : ''}` : '暂停刷新';
  find('communication-pause').setAttribute('aria-pressed', String(view.paused));
  find('communication-live').textContent = view.paused ? '显示已暂停' : '演示回放';
  document.querySelectorAll('[data-comm-tab]').forEach(b => b.setAttribute('aria-selected', String(b.dataset.commTab === view.tab)));
  find('communication-body').setAttribute('aria-labelledby', view.tab === 'events' ? 'communication-events-tab' : 'communication-frames-tab');
  find('communication-severity').hidden = view.tab === 'frames';
  find('communication-related').hidden = !view.related;
  find('communication-related').querySelector('span').textContent = view.related ? '仅显示所选事件明确关联的报文' : '';
  find('communication-head').innerHTML = `<tr><th scope="col">本机记录时间</th><th scope="col">${view.tab === 'events' ? '级别' : '方向'}</th><th scope="col">协议 / 来源</th><th scope="col">${view.tab === 'events' ? '事件内容' : '报文摘要'}</th></tr>`;
  find('communication-rows').innerHTML = rows.map(r => `<tr class="${r.id === view.selected ? 'selected' : ''}" data-comm-record="${r.id}"><td>${r.time}</td><td><span class="communication-pill ${r.kind === 'events' ? r.severity : 'info'}">${r.kind === 'events' ? levelName[r.severity] : r.direction}</span></td><td><span class="communication-protocol">${protocolName(r.protocol)}</span><small>${h(r.channel)}</small></td><td><button data-comm-select="${r.id}" aria-pressed="${r.id === view.selected}">${h(r.summary)}</button></td></tr>`).join('') || `<tr><td colspan="4" class="communication-empty">${view.tab === 'frames' && !modes[view.mode].includes('IEC104') ? '本模式展示 MMS 事件；此原型未提供 MMS 原始报文。' : '没有符合条件的记录，可调整筛选或新增演示事件。'}</td></tr>`;
  find('communication-count').textContent = `显示 ${rows.length} / ${all.filter(r => r.kind === view.tab).length} 条 · ${pendingCount ? `待刷新 ${pendingCount} 条 · ` : ''}演示数据`;
  find('communication-feedback').textContent = view.feedback;
  detail(rows.find(r => r.id === view.selected));
 }
 function append(row) {
  document.dispatchEvent(new CustomEvent('prototype-communication-log', {detail: row}));
  const target = view.paused ? pending : records;
  target.push(row);
  if (target.length > 500) target.shift();
  view.feedback = view.paused ? '已收到演示事件，继续刷新后显示。' : '已追加一条演示事件。';
  if (!view.paused) { view.tab = 'events'; view.selected = row.id; view.related = null; }
  if (!view.paused && !filtered().some(r => r.id === row.id)) view.feedback = '已追加演示事件；当前搜索或筛选未匹配。';
  updateOptions(); render();
 }
 find('communication-open').onclick = () => { open(!view.open); if (view.open) find('communication-events-tab').focus(); };
 find('communication-collapse').onclick = () => open(!view.open);
 find('communication-size').onclick = () => { view.large = !view.large; open(true); };
 document.querySelectorAll('[data-comm-tab]').forEach(b => b.onclick = () => { view.tab = b.dataset.commTab; view.related = null; view.selected = null; open(true); render(); });
 find('communication-protocol').onchange = e => { view.protocol = e.target.value; view.related = null; updateOptions(); render(); };
 find('communication-channel').onchange = e => { view.channel = e.target.value; view.related = null; render(); };
 find('communication-severity').onchange = e => { view.severity = e.target.value; render(); };
 find('communication-search').oninput = e => { view.search = e.target.value; render(); };
 find('communication-rows').onclick = e => { const row = e.target.closest('[data-comm-record]'); if (row) { view.selected = Number(row.dataset.commRecord); render(); } };
 find('communication-pause').onclick = () => {
  view.paused = !view.paused;
  if (!view.paused) records.push(...pending.splice(0));
  view.feedback = view.paused ? '仅暂停列表刷新，任务和通信不受影响。' : '列表已恢复刷新。';
  updateOptions(); render();
 };
 find('communication-unlink').onclick = () => { view.related = null; view.protocol = view.channel = 'all'; updateOptions(); render(); };
 find('communication-clear').onclick = () => {
  for (const list of [records, pending]) for (let i = list.length - 1; i >= 0; --i) if (list[i].mode === view.mode) list.splice(i, 1);
  view.selected = null; view.related = null; view.feedback = '已清空本模式的演示缓存，任务结果保留。'; updateOptions(); render();
 };
 find('communication-demo').onclick = () => {
  const scopedRecord = current().find(r => view.channel !== 'all' && r.channel === view.channel);
  const protocol = scopedRecord?.protocol || (view.protocol !== 'all' ? view.protocol : modes[view.mode][0]);
  const channel = view.channel !== 'all' ? view.channel : protocol === 'IEC104' ? `远动机 ${Math.max(0, state.active) + 1}` : `IED · ${state.ieds.find(i => i.selected)?.name || '未选择'}`;
  const severity = view.severity === 'all' ? 'info' : view.severity;
  const summary = severity !== 'info' ? `${levelName[severity]}演示 · ${protocol === 'IEC104' ? '等待远端响应超时' : 'MMS 接收方关联中断'}` : protocol === 'IEC104' ? '新增遥信接收 · IOA 102 · 5011 开关分位' : '新增模型点更新 · 5011 开关分位';
  append(record(view.mode, protocol, channel, 'events', summary, {severity, endpoint: configuredEndpoint(protocol, channel), time: new Date().toLocaleTimeString('zh-CN', {hour12: false}) + '.000', category: '数据更新', detail: '点击“新增演示事件”生成的本地样例，不发送命令、不连接设备。'}));
 };
 find('mode').addEventListener('change', () => {
  if (view.mode === find('mode').value) return;
  Object.assign(view, {mode: find('mode').value, tab: 'events', protocol: 'all', channel: 'all', severity: 'all', search: '', selected: null, related: null, paused: false, feedback: ''});
  records.push(...pending.splice(0));
  find('communication-search').value = ''; find('communication-severity').value = 'all';
  updateOptions(); render();
 });
 // Only accepted state changes become records; rejected connection clicks add nothing.
 const lastConnection = {IEC104: state.connected, IEC61850: state.server};
 for (const [id, protocol] of [['connect104', 'IEC104'], ['start-server', 'IEC61850']]) {
  find(id).addEventListener('click', () => {
   const ready = protocol === 'IEC104' ? state.connected : state.server;
   if (ready === lastConnection[protocol]) return;
   lastConnection[protocol] = ready;
   if (!modes[view.mode].includes(protocol)) return;
   const channel = protocol === 'IEC104' ? `远动机 ${state.active + 1}` : `IED · ${state.ieds.find(i => i.selected)?.name || '未选择'}`;
   append(record(view.mode, protocol, channel, 'events', ready ? '通信已模拟启动' : '通信未运行', {endpoint: configuredEndpoint(protocol, channel), category: '连接状态', time: new Date().toLocaleTimeString('zh-CN', {hour12: false}) + '.000', detail: '来自通道建立页的演示状态；不表示真实设备在线。'}));
  });
 }
 updateOptions(); render();
 if (new URLSearchParams(location.search).get('preview') === 'communication') { navigate('simulation'); open(true); }
})();
