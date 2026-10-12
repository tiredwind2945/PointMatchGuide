'use strict';
// Browser-only orchestration. No device, system network, or database is accessed.
(() => {
 const find = id => document.getElementById(id);
 const networkPage = find('page-network');
 const preview = find('channel-network-preview');
 const serviceDetails = find('channel-service-details');
 const startup = {phase: 'idle', server: 'idle', channels: Array(4).fill('idle'),
  busy: false, generation: 0, pendingNavigation: false, failureConsumed: false,
  detail: '', editing: false, lastMode: find('mode').value,
  connectedAt: Array(4).fill(''), errors: Array(4).fill(''), attemptedEndpoint: Array(4).fill(''), serverStartedAt: '', serverError: ''};
 const policy = () => ({client: find('mode').value !== '顺序转发',
  server: find('mode').value !== '主站模拟预验收',
  maxChannels: find('mode').value === '主厂站自动对点' ? 1 : 4});
 const enabledChannels = () => state.channels.map((channel, index) => ({...channel, index}))
  .filter(channel => channel.enabled && channel.index < policy().maxChannels);
 const hasClient = () => startup.channels.some(value => value === 'connected');
 const servicesReady = () => (!policy().client || state.connected) && (!policy().server || state.server);
 const frozen = () => startup.busy || state.running || sim.paused;

 const channelText = value => ({connected: '已连接', connecting: '连接中…', failed: '连接失败', waiting: '等待连接', idle: '未连接'})[value];
 const serverText = () => ({idle: '未启动', waiting: '等待启动', applying: '应用网络中…', starting: '启动中…', running: '运行中', failed: '启动失败'})[startup.server];
 const channelTone = value => value === 'connected' ? 'ready' : value === 'failed' ? 'failed' : ['connecting', 'waiting'].includes(value) ? 'pending' : 'idle';
 const timeNow = () => new Date().toLocaleTimeString('zh-CN', {hour12: false});
 // MMS sessions are independent review fixtures, never inferred from configured receivers.
 const demoSessions = [
  {ied: 'C_B5011X', ap: 'S1', peer: '192.0.2.21', network: 'A 网', rcb: 'LLN0.BR.brcb01', reports: 128},
  {ied: 'C_G4500X', ap: 'S1', peer: '192.0.2.30', network: 'A 网', rcb: 'LLN0.RP.urcb01', reports: 42}
 ];
 function facts(items) {
  return `<dl class="channel-details-facts">${items.map(([label, value]) => `<dt>${escapeHtml(label)}</dt><dd>${escapeHtml(value)}</dd>`).join('')}</dl>`;
 }
 function renderServiceDetails() {
  if (!serviceDetails.open) return;
  const is104 = serviceDetails.dataset.protocol === '104';
  const recordingOnly = find('mode').value === '主站模拟预验收';
  find('channel-service-details-title').textContent = is104 ? '104 连接详情' : '61850 接入详情';
  find('channel-service-details-subtitle').textContent = is104
   ? recordingOnly ? '接收记录覆盖全部启用通道；“当前控制”用于遥控与遥调。' : '查看当前模式的启用通道；“当前对点”表示任务使用的通道。'
   : '服务运行状态与客户端接入分别显示；启动服务后仍可能没有 MMS 会话。';
  let html;
  if (is104) {
   const channels = enabledChannels();
   const connected = channels.filter(channel => startup.channels[channel.index] === 'connected').length;
   const failed = channels.filter(channel => startup.channels[channel.index] === 'failed').length;
   const role = policy().maxChannels === 1 ? '主站对点模块' : '远动机';
   html = `<div class="channel-details-overview"><span>已连接 <b>${connected} / ${channels.length}</b></span><span>连接失败 <b>${failed}</b></span><span>公共地址 CA <b>${escapeHtml(find('asdu104').value)}</b></span></div>`;
   html += channels.length ? `<div class="channel-details-list">${channels.map(channel => {
    const value = startup.channels[channel.index];
    const endpoint = `${channel.ip}:${find('port104').value}`;
    const configChanged = value === 'failed' && startup.attemptedEndpoint[channel.index] !== endpoint;
    return `<section class="channel-details-item"><div class="channel-details-item-heading"><div><strong>${role}${policy().maxChannels === 1 ? '' : ' ' + (channel.index + 1)}</strong>${channel.index === state.active ? `<span class="channel-details-current">${recordingOnly ? '当前控制' : '当前对点'}</span>` : ''}</div><span class="channel-details-status" data-state="${configChanged ? 'pending' : channelTone(value)}">${configChanged ? '配置已修改，待重试' : channelText(value)}</span></div>
     ${facts([['目标地址', `${channel.ip || '待配置'}:${find('port104').value}`], ['建立时间', startup.connectedAt[channel.index] || '—'], ['发送 / 接收', '0 / 0 帧'], ['最近收发', '尚无报文']])}
     <p class="channel-details-error"><span>最近错误</span>${startup.errors[channel.index] ? `<b>${escapeHtml(startup.errors[channel.index])}</b>` : '—'}</p></section>`;
   }).join('')}</div>` : '<div class="channel-details-empty"><strong>尚未启用 104 通道</strong><p>在通道配置中添加设备地址并选择当前对点通道。</p></div>';
  } else {
   const sessions = state.server && find('channel-session-scenario').value === 'partial'
    ? demoSessions.filter(session => state.ieds.some(ied => ied.selected && ied.name === session.ied)) : [];
   const network = state.dual ? `${find('service-ip').value} / ${find('service-ip-b').value}` : find('service-ip').value;
   html = `<div class="channel-details-overview"><span>服务 <b>${serverText()}</b></span><span>MMS 会话 <b>${sessions.length}</b></span><span>已启用 RCB <b>${sessions.length}</b></span></div>
    <section class="channel-details-item">${facts([['服务地址', `${network} · MMS ${find('mms-port').value}`], ['启动时间', startup.serverStartedAt || '—']])}${startup.serverError ? `<p class="channel-details-error"><span>最近错误</span><b>${escapeHtml(startup.serverError)}</b></p>` : ''}</section>`;
   html += sessions.length ? `<div class="channel-details-list channel-session-list">${sessions.map(session => `<section class="channel-details-item"><div class="channel-details-item-heading"><div><strong>${session.ied}</strong><span class="channel-details-current">${session.network}</span></div><span class="channel-details-status" data-state="ready">已接入</span></div>
    ${facts([['对端 IP', session.peer], ['接入点 AP', session.ap], ['已启用 RCB', session.rcb], ['Report 提交', `${session.reports} 次`], ['最近提交', startup.serverStartedAt || '—']])}</section>`).join('')}</div>`
    : `<div class="channel-details-empty channel-session-list"><strong>${state.server ? '服务已启动，尚无客户端接入' : startup.server === 'failed' ? '服务启动失败' : startup.busy ? '服务正在准备，尚无客户端接入' : '61850 服务端未启动'}</strong><p>${state.server ? '等待接收设备建立 MMS 会话。可在右上角“演示选项”切换接入样例。' : startup.server === 'failed' ? '处理服务启动问题后重试；MMS 会话会在客户端接入后显示。' : '建立通道后，在这里查看 MMS 会话、已启用 RCB 和报告提交情况。'}</p></div>`;
  }
  const content = find('channel-service-details-content');
  if (content.innerHTML !== html) content.innerHTML = html;
 }
 function openServiceDetails(protocol) {
  serviceDetails.dataset.protocol = protocol;
  serviceDetails.showModal();
  renderServiceDetails();
 }
 function render() {
  const required = policy();
  const onNetworkPage = !networkPage.hidden;
  document.body.classList.toggle('channel-startup-visible', onNetworkPage);
  find('channel-startup-bar').hidden = !onNetworkPage;
  find('channel-startup-bar').dataset.phase = startup.phase;
  document.querySelector('.master-panel').hidden = !required.client;
  document.querySelector('.server-panel').hidden = !required.server;
  document.querySelector('.network-layout').classList.toggle('single-service', !required.client || !required.server);
  document.querySelector('.network-layout').classList.toggle('only-104', !required.server);
  find('channel-scope').textContent = `本模式需要 ${[required.client ? '104' : '', required.server ? '61850' : ''].filter(Boolean).join(' + ')}`;
  const label = required.maxChannels === 1 ? '主站对点模块' : '远动机';
  find('channel-address-title').textContent = `${label}地址`;
  find('channel-address-hint').textContent = `填写${label}的 IP。本机出口自动选择。`;
  find('receiver-hint').textContent = find('mode').value === '站内远动校核'
   ? '填写接收 61850 数据的设备 IP；同一台远动机也使用 104 时，可与左侧地址一致。'
   : '填写接收 61850 数据的设备 IP。';
  document.querySelector('.master-panel .module-header p').textContent = required.maxChannels === 1
   ? '连接主站对点模块，接收测试点数据' : '连接远动机，接收遥信与遥测';
  state.channels.forEach((channel, index) => {
   const row = document.querySelector(`[data-channel-row="${index}"]`);
   row.hidden = index >= required.maxChannels || (!channel.enabled && required.maxChannels > 1);
   row.querySelector('label').lastChild.textContent = required.maxChannels === 1 ? label : `${label} ${index + 1}`;
   const input = row.querySelector('[data-channel-ip]');
   input.setAttribute('aria-label', `${label}${required.maxChannels === 1 ? '' : ' ' + (index + 1)} IP`);
   input.placeholder = `填写${label} IP 地址`;
   row.querySelector('[data-channel-enable]').disabled = frozen() || hasClient();
   const value = startup.channels[index];
   input.disabled = frozen() || !channel.enabled || (hasClient() && (!startup.editing || value === 'connected'));
   const status = row.querySelector('[data-channel-status]');
   status.textContent = !channel.enabled ? '未启用' : ({connected: '已连接', connecting: '连接中…',
    failed: '连接失败', waiting: '等待连接', idle: '未连接'})[value];
   status.dataset.state = value === 'connected' ? 'ready' : value === 'failed' ? 'failed' : ['connecting', 'waiting'].includes(value) ? 'pending' : 'idle';
   status.classList.toggle('good', value === 'connected');
  });
  find('channel-count').textContent = `${enabledChannels().length} / ${required.maxChannels} 已启用`;
  find('channel-add').hidden = required.maxChannels === 1 || enabledChannels().length >= required.maxChannels;
  find('channel-add').disabled = frozen() || hasClient();
  [...find('active-channel').options].forEach((option, index) => {
   option.hidden = index >= required.maxChannels || !state.channels[index].enabled;
   option.textContent = required.maxChannels === 1 ? label : `${label} ${index + 1}`;
  });
  find('active-channel').disabled = frozen() || hasClient();
  networkPage.querySelectorAll('.protocol input,.protocol select').forEach(input => input.disabled = frozen() || hasClient());
  networkPage.querySelectorAll('.server-columns input,.server-columns select,.server-columns button').forEach(input => input.disabled = frozen() || state.server);
  find('sntp-ip').disabled ||= !find('sntp-enabled').checked;
  find('sntp-card').disabled ||= !find('sntp-enabled').checked;
  find('sntp-summary').textContent = find('sntp-enabled').checked ? find('sntp-ip').value || '待填写地址' : '未启用';
  find('server-protocol-summary').textContent = `${find('mask').value} · MMS ${find('mms-port').value}`;
  find('mode').disabled = startup.busy;
  find('channel-scenario').disabled = startup.busy;
  find('channel-reset').disabled = state.running || sim.paused;
  [...find('channel-scenario').options].forEach(option => option.disabled =
   (option.value === 'client-failure' && !required.client) || (option.value === 'server-failure' && !required.server));
  if (find('channel-scenario').selectedOptions[0].disabled) find('channel-scenario').value = 'success';
  find('connect104').hidden = !hasClient();
  find('connect104').textContent = '断开 104';
  find('connect104').disabled = frozen();
  find('start-server').hidden = !state.server;
  find('start-server').textContent = '停止 61850';
  find('start-server').disabled = frozen();
  const readyCount = enabledChannels().filter(channel => startup.channels[channel.index] === 'connected').length;
  const failedCount = enabledChannels().filter(channel => startup.channels[channel.index] === 'failed').length;
  find('channel-edit').hidden = startup.editing || startup.busy || (failedCount === 0 && startup.server !== 'failed');
  find('channel-edit').disabled = frozen();
  const clientText = `${readyCount} / ${enabledChannels().length} 已连接${failedCount ? ` · ${failedCount} 失败` : ''}`;
  find('channel-104-service').hidden = !required.client;
  find('channel-104-service').dataset.state = failedCount ? 'failed' : state.connected ? 'ready' : startup.busy ? 'pending' : 'idle';
  find('channel-104-summary').textContent = clientText;
  find('channel-61850-service').hidden = !required.server;
  find('channel-61850-service').dataset.state = state.server ? 'ready' : startup.server === 'failed' ? 'failed' : startup.busy ? 'pending' : 'idle';
  find('channel-61850-summary').textContent = serverText();
  find('channel-session-scenario').disabled = !required.server;
  if (serviceDetails.open && (!onNetworkPage || (serviceDetails.dataset.protocol === '104' ? !required.client : !required.server))) serviceDetails.close();
  renderServiceDetails();
  find('channel-startup-title').textContent = {idle: '准备建立通道', confirm: '等待确认网络方案',
   running: '正在建立通道', failed: '通道尚未全部就绪', ready: '所需通道已全部就绪',
   cancelled: '本次建立已取消', invalid: '请先完善通道配置'}[startup.phase];
  find('channel-startup-detail').textContent = startup.detail || '配置自动保存，全部就绪后进入数据模拟。';
  find('channel-start').textContent = startup.busy ? '正在建立…' : servicesReady() ? '进入数据模拟'
   : startup.phase === 'failed' || failedCount > 0 ? '重试失败项' : '建立通道';
  find('channel-start').disabled = frozen();
  find('channel-stop').hidden = !hasClient() && !state.server;
  find('channel-stop').disabled = frozen();
  find('channel-operation-wrap').hidden = !hasClient() && !state.server;
  find('channel-more').disabled = frozen();
  if (!onNetworkPage || frozen() || find('channel-operation-wrap').hidden) closeOperationMenu();
  find('sim-104-status').hidden = !required.client;
  find('sim-61850-status').hidden = !required.server;
  find('simulation-subtitle').hidden = !required.client;
  find('simulation-subtitle').textContent = `当前通道：${required.maxChannels === 1 ? label : state.active < 0 ? '未选择' : label + ' ' + (state.active + 1)}`;
  find('connection-status').textContent = [required.client ? `104 ${clientText}` : '', required.server ? `61850 ${serverText()}` : ''].filter(Boolean).join('　|　');
  find('connection-status').hidden = onNetworkPage;
 }

 function invalid(message, element) {
  startup.phase = 'invalid'; startup.detail = message; startup.pendingNavigation = false;
  if (element) {
   for (let ancestor = element.parentElement; ancestor; ancestor = ancestor.parentElement)
    if (ancestor.tagName === 'DETAILS') ancestor.open = true;
   element.setAttribute('aria-invalid', 'true'); element.focus();
  }
  render();
  return false;
 }
 function validate() {
  networkPage.querySelectorAll('[aria-invalid]').forEach(input => input.removeAttribute('aria-invalid'));
  if (policy().client && !state.connected) {
   const channels = enabledChannels();
   if (!channels.length)
    return invalid('请至少添加或启用一个 104 通道。', policy().maxChannels === 1
     ? document.querySelector('[data-channel-enable="0"]') : find('channel-add'));
   if (!channels.some(channel => channel.index === state.active))
    return invalid('请至少启用一个 104 通道，并选择已启用的当前通道。', find('active-channel'));
   for (const channel of channels) if (!validIp(channel.ip))
    return invalid(`104 通道 ${channel.index + 1}：请填写有效的 IPv4 地址。`, document.querySelector(`[data-channel-ip="${channel.index}"]`));
   const duplicate = channels.find((channel, index) => channels.some((other, position) => position < index && other.ip === channel.ip));
   if (duplicate)
    return invalid('启用的 104 通道不能使用重复的目标 IP。', document.querySelector(`[data-channel-ip="${duplicate.index}"]`));
   for (const id of ['port104', 'asdu104', 'timeout104']) if (!find(id).checkValidity())
    return invalid('请检查 104 端口、公共地址和超时范围。', find(id));
  }
  if (policy().server && !state.server) {
   if (!state.ieds.some(ied => ied.selected)) return invalid('当前工程没有可模拟的 IED，请检查 SCD 导入。', find('ied-summary'));
   if (!validIp(find('service-ip').value)) return invalid('请填写有效的 61850 服务地址 A。', find('service-ip'));
   if (!validMask(find('mask').value)) return invalid('请填写有效的子网掩码。', find('mask'));
   if (state.dual && (find('server-card').value === find('server-card-b').value || !validIp(find('service-ip-b').value)))
    return invalid('双网需要使用不同网卡，并填写有效的 B 网服务地址。', find('service-ip-b'));
   if (!state.receivers.length) return invalid('请添加至少一个接收设备。', find('add-receiver'));
   for (let index = 0; index < state.receivers.length; ++index) {
    const receiver = state.receivers[index];
    for (const key of state.dual ? ['ip', 'ipB'] : ['ip']) if (!validIp(receiver[key]))
     return invalid(`接收设备 ${index + 1}：请填写有效的${key === 'ipB' ? ' B 网' : ''}设备 IP。`, document.querySelector(`[data-receiver="${index}"][data-key="${key}"]`));
   }
   if (new Set(state.receivers.map(receiver => receiver.ip)).size !== state.receivers.length)
    return invalid('接收设备 IP 不能重复。', document.querySelector('[data-receiver="1"][data-key="ip"]'));
   if (find('sntp-enabled').checked && !validIp(find('sntp-ip').value))
    return invalid('请填写有效的 SNTP 对时 IP。', find('sntp-ip'));
  }
  return true;
 }
 function enterSimulation() {
  const requiredFiles = find('mode').value === '主站模拟预验收' ? [2]
   : find('mode').value === '站内远动校核' ? [0, 1] : [0, 1, 2];
  if (!requiredFiles.every(index => fileData[index].loaded)) {
   startup.detail = '服务已就绪，工程文件尚不完整。请先完成数据导入，再进入数据模拟。';
   render(); toast(startup.detail); return;
  }
  startup.pendingNavigation = false;
  navigate('simulation');
  document.querySelector('.nav-button[data-go="simulation"]').focus();
  toast('通道已就绪 · 对点任务等待你主动开始');
 }
 function refreshConnection() {
  state.connected = policy().client && enabledChannels().length > 0
   && enabledChannels().every(channel => startup.channels[channel.index] === 'connected');
  updateConnection(); renderChannels(); render();
 }
 const delay = duration => new Promise(resolve => setTimeout(resolve, duration));
 async function establish(generation) {
  const current = () => generation === startup.generation;
  const scenario = startup.failureConsumed ? 'success' : find('channel-scenario').value;
  startup.failureConsumed = true;
  startup.phase = 'running';
  if (policy().server && !state.server) {
   startup.server = 'applying'; startup.detail = '正在应用 61850 网络方案…'; render();
   await delay(850); if (!current()) return;
   startup.server = 'starting';
   startup.detail = find('sntp-enabled').checked ? '正在完成首次对时并启动 61850 服务…' : '网络准备完成，正在启动 61850 服务…';
   render(); await delay(850); if (!current()) return;
   if (scenario === 'server-failure') {
    startup.server = 'failed'; startup.phase = 'failed'; startup.busy = false;
    startup.pendingNavigation = false;
    startup.channels = startup.channels.map(value => value === 'connected' ? value : 'idle');
    startup.detail = '61850 启动失败：服务端口被占用（演示）。请处理后重试。'
     + (policy().client ? '104 尚未开始连接。' : '');
    startup.serverError = '服务端口被占用（演示）';
    log('61850 模拟启动失败：服务端口被占用', 'log.comm'); refreshConnection(); return;
   }
   state.server = true; startup.server = 'running'; startup.serverError = ''; startup.serverStartedAt = timeNow();
   log('61850 服务已模拟启动', 'log.comm'); refreshConnection();
  }
  if (policy().client) {
   const channels = enabledChannels();
   const failureIndex = channels[1]?.index ?? channels[0].index;
   for (const channel of channels) {
    if (startup.channels[channel.index] === 'connected') continue;
    startup.channels[channel.index] = 'connecting';
    startup.errors[channel.index] = ''; startup.connectedAt[channel.index] = '';
    startup.attemptedEndpoint[channel.index] = `${channel.ip}:${find('port104').value}`;
    startup.detail = `正在连接 104 通道 ${channel.index + 1}，已就绪的服务保持运行。`;
    refreshConnection(); await delay(850); if (!current()) return;
    startup.channels[channel.index] = scenario === 'client-failure' && channel.index === failureIndex ? 'failed' : 'connected';
    startup.errors[channel.index] = startup.channels[channel.index] === 'failed' ? `${startup.attemptedEndpoint[channel.index]} 连接超时（演示），请检查目标地址及设备状态。` : '';
    startup.connectedAt[channel.index] = startup.channels[channel.index] === 'connected' ? timeNow() : '';
    refreshConnection();
   }
  }
  startup.busy = false;
  if (!servicesReady()) {
   startup.phase = 'failed'; startup.pendingNavigation = false;
   const failed = enabledChannels().filter(channel => startup.channels[channel.index] === 'failed').map(channel => channel.index + 1).join('、');
   startup.detail = `104 通道 ${failed} 连接超时（演示）。请检查设备和地址后重试，已连接的通道保持运行。`;
   log(`104 通道 ${failed} 模拟连接失败`, 'log.comm'); render(); return;
  }
  startup.phase = 'ready';
  startup.detail = startup.pendingNavigation ? '全部就绪，即将进入数据模拟；对点任务由你主动开始。' : '全部就绪，可以进入数据模拟；对点任务由你主动开始。';
  log('当前模式所需通信服务已全部就绪', 'log.comm'); render();
  if (current() && startup.pendingNavigation && !networkPage.hidden) enterSimulation();
 }
 function cancelPreview() {
  if (startup.phase !== 'confirm') return;
  ++startup.generation; startup.busy = false; startup.pendingNavigation = false;
  startup.phase = 'cancelled';
  startup.detail = '配置已保存，本次未应用网络或启动新的服务。';
  if (preview.open) preview.close();
  startup.server = state.server ? 'running' : 'idle';
  startup.channels = startup.channels.map(value => value === 'connected' ? value : 'idle');
  render(); find('channel-start').focus();
 }
 function start() {
  if (frozen()) return;
  if (servicesReady()) { enterSimulation(); return; }
  if (!validate()) return;
  startup.editing = false;
  const required = policy();
  startup.busy = true; startup.pendingNavigation = true;
  const generation = ++startup.generation;
  enabledChannels().forEach(channel => {
   if (startup.channels[channel.index] !== 'connected') startup.channels[channel.index] = 'waiting';
  });
  saveDraft(false);
  if (required.server && !state.server) {
   startup.phase = 'confirm'; startup.server = 'waiting';
   startup.detail = '请确认网络方案，确认后继续建立当前模式所需的通道。';
   const selected = state.ieds.filter(ied => ied.selected);
   find('channel-preview-content').innerHTML = `<dl class="channel-preview-grid">
    <dt>当前模式</dt><dd>${escapeHtml(find('mode').value)}</dd>
    <dt>服务网卡 A</dt><dd>${escapeHtml(find('server-card').value)}</dd>
    <dt>服务地址 A</dt><dd>${escapeHtml(find('service-ip').value)} / ${escapeHtml(find('mask').value)}</dd>
    ${state.dual ? `<dt>服务网卡 B</dt><dd>${escapeHtml(find('server-card-b').value)}</dd><dt>服务地址 B</dt><dd>${escapeHtml(find('service-ip-b').value)}</dd>` : ''}
    <dt>模拟 IED</dt><dd>${selected.length} 台</dd>
    <dt>接收设备 IP</dt><dd>${state.receivers.map(receiver => escapeHtml(receiver.ip) + (state.dual ? ' / ' + escapeHtml(receiver.ipB) : '')).join('、')}</dd>
    <dt>SNTP 对时</dt><dd>${find('sntp-enabled').checked ? escapeHtml(find('sntp-ip').value) : '未启用'}</dd>
    </dl><div class="channel-preview-steps"><strong>确认后的操作</strong><p>应用网络方案 → ${find('sntp-enabled').checked ? '首次对时 → ' : ''}启动 61850${required.client ? ` → 连接 ${enabledChannels().length} 个启用的 104 通道` : ''}</p><p>全部就绪后进入数据模拟，对点任务需手动开始。</p></div>`;
   render(); preview.showModal();
  } else { render(); void establish(generation); }
 }
 function reset() {
  if (state.running || sim.paused) return;
  ++startup.generation; startup.busy = false; startup.pendingNavigation = false;
  startup.failureConsumed = false; startup.phase = 'idle'; startup.detail = ''; startup.editing = false;
  startup.channels.fill('idle'); startup.server = 'idle'; state.connected = false; state.server = false;
  startup.connectedAt.fill(''); startup.errors.fill(''); startup.attemptedEndpoint.fill(''); startup.serverStartedAt = ''; startup.serverError = '';
  if (preview.open) preview.close();
  if (serviceDetails.open) serviceDetails.close();
  if (state.active >= policy().maxChannels) state.active = 0;
  renderChannels(); renderReceivers(); renderIeds(); updateConnection(); render();
 }
 find('channel-start').onclick = start;
 find('channel-104-details').onclick = () => openServiceDetails('104');
 find('channel-61850-details').onclick = () => openServiceDetails('61850');
 find('channel-service-details-close').onclick = () => serviceDetails.close();
 serviceDetails.addEventListener('close', () => {
  if (networkPage.hidden) return;
  const protocol = serviceDetails.dataset.protocol;
  if (protocol === '104' ? policy().client : policy().server) find(`channel-${protocol}-details`).focus();
 });
 find('channel-session-scenario').onchange = () => {
  document.querySelector('.channel-demo').open = false;
  render();
 };
 find('channel-add').onclick = () => {
  if (frozen() || hasClient()) return;
  const index = state.channels.findIndex((channel, position) => !channel.enabled && position < policy().maxChannels);
  if (index < 0) return;
  state.channels[index].enabled = true;
  if (state.active < 0) state.active = index;
  renderChannels(); render();
  document.querySelector(`[data-channel-ip="${index}"]`).focus();
 };
 find('channel-edit').onclick = () => {
  if (frozen()) return;
  startup.editing = true; startup.pendingNavigation = false;
  startup.detail = '修改未就绪服务的配置后重试，已连接的通道保持运行。';
  render();
  const failed = enabledChannels().find(channel => startup.channels[channel.index] === 'failed');
  const input = failed ? document.querySelector(`[data-channel-ip="${failed.index}"]`) : find('mask');
  for (let ancestor = input.parentElement; ancestor; ancestor = ancestor.parentElement)
   if (ancestor.tagName === 'DETAILS') ancestor.open = true;
  input.focus();
 };
 find('channel-reset').onclick = reset;
 find('channel-preview-cancel').onclick = cancelPreview;
 preview.addEventListener('cancel', event => { event.preventDefault(); cancelPreview(); });
 find('channel-preview-apply').onclick = () => {
  if (startup.phase !== 'confirm') return;
  preview.close(); void establish(startup.generation);
 };
 find('channel-scenario').onchange = () => {
  startup.failureConsumed = false; document.querySelector('.channel-demo').open = false; render();
 };
 find('channel-stop').onclick = () => { reset(); log('全部模拟通信服务已停止', 'log.comm'); };
 find('connect104').onclick = () => {
  if (frozen()) return;
  startup.pendingNavigation = false; startup.channels.fill('idle'); startup.phase = 'idle'; startup.detail = ''; startup.editing = false;
  startup.connectedAt.fill(''); startup.errors.fill(''); startup.attemptedEndpoint.fill('');
  refreshConnection(); log('104 全部模拟通道已断开', 'log.comm');
 };
 find('start-server').onclick = () => {
  if (frozen()) return;
  startup.pendingNavigation = false; state.server = false; startup.server = 'idle';
  startup.serverStartedAt = ''; startup.serverError = '';
  startup.phase = 'idle'; startup.detail = ''; startup.editing = false;
  renderReceivers(); renderIeds(); refreshConnection(); log('61850 模拟服务已停止', 'log.comm');
 };
 find('sim-stop-service').onclick = () => {
  if (state.running || sim.paused) { toast('请先停止当前任务'); return; }
  reset(); log('全部模拟通信服务已停止', 'log.comm');
 };
 function closeOperationMenu(restoreFocus = false) {
  find('channel-operation-menu').hidden = true;
  find('channel-more').setAttribute('aria-expanded', 'false');
  if (restoreFocus)
   (find('channel-operation-wrap').hidden ? find('channel-start') : find('channel-more')).focus();
 }
 find('channel-more').onclick = () => {
  if (frozen()) return;
  if (!find('channel-operation-menu').hidden) { closeOperationMenu(true); return; }
  find('channel-operation-menu').hidden = false;
  find('channel-more').setAttribute('aria-expanded', 'true');
  find('channel-operation-menu').querySelector('button:not([hidden])').focus();
 };
 find('channel-operation-menu').addEventListener('click', event => {
  if (event.target.closest('button')) closeOperationMenu(true);
 });
 document.addEventListener('click', event => {
  if (!event.target.closest('#channel-operation-wrap')) closeOperationMenu();
 });
 document.addEventListener('keydown', event => {
  if (find('channel-operation-menu').hidden) return;
  if (event.key === 'Escape') { event.preventDefault(); closeOperationMenu(true); }
  else if (event.key === 'Tab') closeOperationMenu();
 });
 find('channel-operation-menu').addEventListener('keydown', event => {
  if (!['ArrowDown', 'ArrowUp', 'Home', 'End'].includes(event.key)) return;
  event.preventDefault();
  const items = [...find('channel-operation-menu').querySelectorAll('button:not([hidden])')];
  const index = items.indexOf(document.activeElement);
  items[event.key === 'Home' ? 0 : event.key === 'End' ? items.length - 1
   : (index + (event.key === 'ArrowDown' ? 1 : -1) + items.length) % items.length].focus();
 });
 // Review-only service snapshots keep the workbench and channel page in sync.
 document.addEventListener('prototype-demo-services', event => {
  if (!['站内远动校核', '主站模拟预验收', '主厂站自动对点', '顺序转发'].includes(find('mode').value) || startup.busy) return;
  const snapshot = event.detail || {};
  if (typeof snapshot.server === 'boolean') {
   state.server = policy().server && snapshot.server;
   startup.server = state.server ? 'running' : 'idle';
   startup.serverStartedAt = state.server ? startup.serverStartedAt || timeNow() : ''; startup.serverError = '';
  }
  if (typeof snapshot.connected === 'boolean') {
   startup.channels.fill('idle');
   startup.connectedAt.fill(''); startup.errors.fill(''); startup.attemptedEndpoint.fill('');
   if (policy().client && snapshot.connected)
    enabledChannels().forEach(channel => { startup.channels[channel.index] = 'connected'; startup.connectedAt[channel.index] = timeNow(); });
  }
  startup.phase = (!policy().client || hasClient()) && (!policy().server || state.server) ? 'ready' : 'idle';
  startup.pendingNavigation = false;
  startup.detail = '';
  renderReceivers(); renderIeds(); refreshConnection();
 });
 document.addEventListener('prototype-connection-change', render);
 document.addEventListener('prototype-navigation', event => {
  if (event.detail.page !== 'network') {
   startup.pendingNavigation = false;
   if (startup.phase === 'ready') startup.detail = '全部就绪，可以进入数据模拟；对点任务由你主动开始。';
  }
  render();
 });
 find('mode').addEventListener('change', () => {
  if (startup.lastMode === find('mode').value) return;
  startup.lastMode = find('mode').value; reset();
 });
 networkPage.addEventListener('change', event => {
  render();
  if (event.target.hasAttribute('data-channel-enable') && !event.target.checked && policy().maxChannels > 1)
   find('channel-add').focus();
 });
 networkPage.addEventListener('input', event => { event.target.removeAttribute('aria-invalid'); render(); });
 networkPage.addEventListener('click', () => queueMicrotask(render));
 const review = new URLSearchParams(location.search);
 if (review.get('preview') === 'connections') {
  find('mode').value = '主厂站自动对点';
  find('mode').dispatchEvent(new Event('change', {bubbles: true}));
  navigate('network');
 }
 if (review.get('preview') === 'manual') {
  find('mode').value = '主站模拟预验收';
  find('mode').dispatchEvent(new Event('change', {bubbles: true}));
  document.dispatchEvent(new CustomEvent('prototype-demo-services', {
   detail: {connected: review.get('services') !== 'off', server: false}
  }));
  navigate('simulation');
 }
 render();
})();
