'use strict';
// Browser-only orchestration. No device, system network, or database is accessed.
(() => {
 const find = id => document.getElementById(id);
 const networkPage = find('page-network');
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
 // Move the existing controls into the device layout for this mode; other modes retain their own layout.
 const stationMoves = [
  ['.receiver-section', 'station-receivers'], ['#client-protocol', 'station-client-protocol'],
  ['#server-protocol', 'station-server-protocol'], ['#ied-summary', 'station-ied-summary'],
  ['.channel-body .active-channel', 'station-current-channel'], ['.time-panel', 'station-time'],
  ['#server-network-mode', 'station-network-mode'], ['#server-network-fields', 'station-network-fields'],
  ['#server-mask-field', 'station-network-mask'], ['.client-network', 'station-uplink-shared']
 ].map(([selector, destination]) => {
  const element = document.querySelector(selector), marker = document.createComment('layout position');
  element.before(marker); return {element, marker, destination: find(destination)};
 });
 const switchNetwork=find('switch-network'), switchMarker=document.createComment('switch network position');
 switchNetwork.before(switchMarker);
 function stationLayout(enabled) {
  document.querySelector('.network-layout').classList.toggle('station-view', enabled);
  find('station-device-view').hidden = !enabled;
  find('station-device-view').classList.toggle('no-sidebar', enabled);
  const sequenceSwitch=enabled&&find('mode').value==='顺序转发'&&!state.directLink;
  for (const {element, marker, destination} of stationMoves) {
   const target=sequenceSwitch&&element.id==='server-network-mode'?find('sequence-switch-mode'):destination;
   if (enabled && element.parentElement !== target) target.append(element);
   else if (!enabled && marker.nextSibling !== element) marker.after(element);
  }
  const station = find('mode').value === '站内远动校核';
  const stationSwitch=enabled&&station&&!state.directLink;
  const masterSwitch=enabled&&masterMode()&&!state.directLink;
  const manualSwitch=enabled&&find('mode').value==='主站模拟预验收'&&!state.directLink;
  const sharedSwitch=stationSwitch||masterSwitch||manualSwitch;
  find('station-shared-network').hidden = !enabled || state.directLink || sequenceSwitch;
  find('sequence-switch-mode').hidden = !sequenceSwitch;
  switchNetwork.classList.toggle('sequence-switch-layout',sequenceSwitch);
  find('station-shared-network').classList.toggle('station-switch-layout',sharedSwitch);
  find('station-shared-network').classList.toggle('master-switch-layout',masterSwitch);
  if(sharedSwitch&&switchNetwork.parentElement!==find('station-shared-network'))find('station-shared-network').prepend(switchNetwork);
  else if(!sharedSwitch&&switchMarker.nextSibling!==switchNetwork)switchMarker.after(switchNetwork);
  find('station-uplink-shared').hidden = !policy().client || state.directLink;
  find('station-downlink-shared').hidden = !policy().server || state.directLink || sharedSwitch || sequenceSwitch;
  document.querySelector('.client-network h2').textContent = stationSwitch ? '104 本机地址' : station ? '104 上行网络' : '104 本机网络';
  find('server-network-mode').querySelector('h2').textContent = sequenceSwitch ? '61850 网络' : stationSwitch ? '网络模式' : station ? '61850 下行网络' : '61850 本机网络';
  document.querySelector('.receiver-section > .row h2').textContent = enabled ? '接入设备' : '接入方案配置';
  find('add-receiver').textContent = '添加远动机';
  find('add-backend').hidden = find('mode').value === '主站模拟预验收' || masterMode();
  find('add-receiver').hidden = masterMode();
  document.querySelector('.device-add-actions').hidden = masterMode();
  find('station-ied-summary').hidden = !policy().server;
  find('ied-summary').firstElementChild.textContent = '模拟 IED';
 }

 const settingsDialog = find('channel-settings');
 let settingsIeds = [], settingsTab = '104', settingsReadOnly = false;
 const settingsFields = ['port104', 'asdu104', 'timeout104', 'cot104', 'receiveIoaOffset'];
 function selectSettingsTab(tab) {
  settingsTab = tab;
  for (const name of ['104', '61850']) {
   const button = find('settings-tab-' + name), selected = name === tab;
   button.setAttribute('aria-selected', String(selected));
   button.tabIndex = selected ? 0 : -1;
   find('settings-panel-' + name).hidden = !selected;
  }
 }
 function renderSettingsIeds() {
  const query = find('settings-ied-search').value.trim().toLowerCase();
  const selected = settingsIeds.filter(ied => ied.selected).length;
  find('settings-ied-count').textContent = `已选 ${selected} / ${settingsIeds.length} 台`;
  const all = find('settings-ied-all');
  all.checked = settingsIeds.length > 0 && selected === settingsIeds.length;
  all.indeterminate = selected > 0 && selected < settingsIeds.length;
  const rows = settingsIeds.map((ied, index) => ({...ied, index})).filter(ied => `${ied.name} ${ied.ip} ${ied.ipB}`.toLowerCase().includes(query));
  find('settings-ied-list').innerHTML = rows.length ? rows.map(ied => `<label class="settings-ied-row"><input type="checkbox" data-ied-index="${ied.index}" ${ied.selected ? 'checked' : ''} ${settingsReadOnly ? 'disabled' : ''}><span><strong>${escapeHtml(ied.name)}</strong><small>服务 IP ${escapeHtml(ied.ip || '未配置')}${state.dual && ied.ipB ? ` · B 网 ${escapeHtml(ied.ipB)}` : ''}</small></span></label>`).join('') : '<p class="settings-empty">没有匹配的 IED</p>';
 }
 function openSettings(tab, error = '') {
  if (settingsDialog.open) return;
  settingsReadOnly = frozen() || hasClient() || state.server;
  find('channel-settings-description').textContent = policy().client && policy().server ? '配置协议参数与模拟 IED 范围' : policy().client ? '配置 104 协议参数' : '配置 61850 协议参数与模拟 IED 范围';
  settingsIeds = state.ieds.map(ied => ({...ied}));
  for (const id of settingsFields) {
   find('settings-' + id).value = find(id).value;
   find('settings-' + id).disabled = settingsReadOnly;
   find('settings-' + id).removeAttribute('aria-invalid');
  }
  find('settings-104-description').textContent = masterMode() ? '连接主站对点模块时使用' : '连接远动机时使用';
  find('settings-timeout104-label').hidden = masterMode();
  find('settings-receive-offset-label').hidden = !masterMode();
  find('settings-ied-search').value = '';
  find('settings-ied-all').disabled = settingsReadOnly;
  const stationSwitch = find('mode').value === '站内远动校核' && !state.directLink;
  const sequenceSwitch = find('mode').value === '顺序转发' && !state.directLink;
  find('settings-ied-network').hidden = !stationSwitch && !sequenceSwitch;
  find('settings-ied-network').querySelector('h3').textContent = sequenceSwitch ? '61850 网络设置' : 'IED 地址掩码';
  find('settings-ied-mask-a').value = find('mask').value;
  find('settings-ied-mask-b').value = find('master-mask-b').value;
  find('settings-ied-gateway-a').value = find('station-shared-gateway').value;
  find('settings-ied-mask-b-label').hidden = !state.dual;
  find('settings-ied-gateway-a-label').hidden = !sequenceSwitch;
  find('settings-ied-gateway-a-label').firstChild.textContent = '本机默认网关（选填）';
  for (const id of ['settings-ied-mask-a', 'settings-ied-mask-b', 'settings-ied-gateway-a']) {
   find(id).disabled = settingsReadOnly;
   find(id).removeAttribute('aria-invalid');
  }
  find('settings-ied-mask-a-label').firstChild.textContent = state.dual ? 'A 网子网掩码' : '子网掩码';
  find('settings-tab-104').hidden = !policy().client;
  find('settings-tab-61850').hidden = !policy().server;
  if ((tab === '104' && !policy().client) || (tab === '61850' && !policy().server)) tab = policy().client ? '104' : '61850';
  find('channel-settings-save').hidden = settingsReadOnly;
  find('channel-settings-cancel').textContent = settingsReadOnly ? '关闭' : '取消';
  find('channel-settings-hint').textContent = settingsReadOnly ? '通信运行期间可查看配置' : '保存后，在建立通道时生效';
  find('channel-settings-error').textContent = error;
  find('channel-settings-error').hidden = !error;
  renderSettingsIeds(); selectSettingsTab(tab); settingsDialog.showModal();
 }
 find('channel-settings-open').addEventListener('click', () => openSettings(policy().client ? '104' : '61850'));
 find('ied-summary').addEventListener('click', () => openSettings('61850'));
 find('ied-summary').addEventListener('keydown', event => {
  if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); openSettings('61850'); }
 });
 for (const tab of ['104', '61850']) find('settings-tab-' + tab).addEventListener('click', () => selectSettingsTab(tab));
 document.querySelector('.channel-settings-tabs').addEventListener('keydown', event => {
  if (!['ArrowLeft', 'ArrowRight'].includes(event.key) || !policy().client || !policy().server) return;
  event.preventDefault(); selectSettingsTab(settingsTab === '104' ? '61850' : '104'); find('settings-tab-' + settingsTab).focus();
 });
 find('settings-ied-search').addEventListener('input', renderSettingsIeds);
 find('settings-ied-list').addEventListener('change', event => {
  if (event.target.dataset.iedIndex === undefined || settingsReadOnly) return;
  settingsIeds[Number(event.target.dataset.iedIndex)].selected = event.target.checked;
  const active = Number(event.target.dataset.iedIndex); renderSettingsIeds();
  find('settings-ied-list').querySelector(`[data-ied-index="${active}"]`)?.focus();
 });
 find('settings-ied-all').addEventListener('change', event => {
  if (settingsReadOnly) return;
  settingsIeds.forEach(ied => { ied.selected = event.target.checked; }); renderSettingsIeds();
 });
 find('channel-settings-save').addEventListener('click', () => {
  if (settingsReadOnly) return;
  if (!find('settings-ied-network').hidden) {
   for (const id of ['settings-ied-mask-a', ...(state.dual ? ['settings-ied-mask-b'] : [])]) {
    const input = find(id);
    if (!validMask(input.value.trim())) {
     selectSettingsTab('61850'); input.setAttribute('aria-invalid', 'true'); input.focus();
     find('channel-settings-error').textContent = '请填写有效的 IED 地址子网掩码。'; find('channel-settings-error').hidden = false; return;
    }
   }
   if (find('mode').value === '顺序转发') for (const id of ['settings-ied-gateway-a']) {
    const input = find(id);
    if (input.value.trim() && !validIp(input.value.trim())) {
     selectSettingsTab('61850'); input.setAttribute('aria-invalid', 'true'); input.focus();
     find('channel-settings-error').textContent = '请填写有效的网关，或留空。'; find('channel-settings-error').hidden = false; return;
    }
   }
  }
  if (policy().client) for (const id of settingsFields.slice(0, 3)) {
   const input = find('settings-' + id);
   if (!input.checkValidity() || !input.value.trim()) {
    selectSettingsTab('104'); input.setAttribute('aria-invalid', 'true'); input.focus();
    find('channel-settings-error').textContent = '请检查 104 端口、公共地址和超时范围。'; find('channel-settings-error').hidden = false; return;
   }
  }
  if (policy().client && masterMode()) {
   const offset = find('settings-receiveIoaOffset');
   if (!offset.value.trim() || !offset.checkValidity()) {
    selectSettingsTab('104'); offset.setAttribute('aria-invalid', 'true'); offset.focus();
    find('channel-settings-error').textContent = '请填写有效的接收 IOA 偏移。'; find('channel-settings-error').hidden = false; return;
   }
  }
  if (policy().client) for (const id of settingsFields) find(id).value = find('settings-' + id).value;
  if (!find('settings-ied-network').hidden) {
   find('mask').value = find('settings-ied-mask-a').value.trim();
   if (state.dual) {
    find('master-mask-b').value = find('settings-ied-mask-b').value.trim();
    document.querySelector('[data-station-shared-b="master-mask-b"]').value = find('master-mask-b').value;
   }
   if (find('mode').value === '顺序转发') {
    find('station-shared-gateway').value = find('settings-ied-gateway-a').value.trim();
   }
  }
  if (policy().server) state.ieds.forEach((ied, index) => { ied.selected = settingsIeds[index].selected; });
  renderIeds(); updateIedNetworkHints(); saveDraft(false); settingsDialog.close(); render();
 });
 find('channel-settings-close').addEventListener('click', () => settingsDialog.close());
 find('channel-settings-cancel').addEventListener('click', () => settingsDialog.close());
 settingsDialog.addEventListener('close', () => { if (!networkPage.hidden) find('channel-settings-open').focus(); });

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
   const carrier = state.receivers.find(isIedAddressCarrier)?.directInterface;
   const network = `已选 ${state.ieds.filter(ied => ied.selected).length} 台 IED · ${state.directLink ? carrier || '待选择网卡' : find('switch-card').value}`;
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
  const sharedDevices = usesDeviceLinks();
  stationLayout(sharedDevices);
  document.querySelector('.network-layout').classList.toggle('device-shared', sharedDevices);
  find('device-link-summary').hidden = !sharedDevices;
  const onNetworkPage = !networkPage.hidden;
  find('station-shared-conflict').hidden=true;
  document.body.classList.toggle('channel-startup-visible', onNetworkPage);
  find('channel-startup-bar').hidden = !onNetworkPage;
  find('channel-startup-bar').dataset.phase = startup.phase;
  find('channel-settings-open').disabled = frozen();
  document.querySelector('.master-panel').hidden = !required.client;
  document.querySelector('.server-panel').hidden = !required.server;
  document.querySelector('.time-panel').hidden = !required.server || (state.directLink && !sharedDevices);
  document.querySelector('.client-column').hidden = !required.client && (!required.server || state.directLink);
  document.querySelector('.network-layout').classList.toggle('single-service', !required.client || !required.server);
  document.querySelector('.network-layout').classList.toggle('only-104', !required.server);
  document.querySelector('.network-layout').classList.toggle('only-61850', !required.client);
  find('channel-scope').textContent = `本模式需要 ${[required.client ? '104' : '', required.server ? '61850' : ''].filter(Boolean).join(' + ')}`;
  const label = required.maxChannels === 1 ? '主站对点模块' : '远动机';
  find('channel-address-title').textContent = `${label}地址`;
  find('channel-address-hint').textContent = `填写${label}的 IP。本机出口自动选择。`;
  find('receiver-hint').textContent = find('mode').value === '站内远动校核'
   ? (state.directLink ? '远动机上行与下行分别配置地址与本机网络。' : '分别填写远动机上行、下行与监控后台的设备 IP。')
   : find('mode').value === '主厂站自动对点' ? '主站对点模块通过 104 连接；远动机通过 61850 接收模拟数据。'
   : find('mode').value === '主站模拟预验收' ? '填写通过 104 接入的远动机地址。' : '选择需要接收 61850 数据的设备。';
  find('access-direct-hint').textContent = required.server ? (find('mode').value === '站内远动校核' ? '远动机上行与下行分别连接；请填写各侧接口和本机网卡。' : masterMode() ? '请为两台设备选择各自的网卡并填写地址。' : '选择用于模拟 IED 的网卡。') : '每台设备选择一张网卡并填写对应的本机 IP。';
  document.querySelector('.master-panel .module-header p').textContent = required.maxChannels === 1
   ? '连接主站对点模块，接收数据' : '连接远动机，接收数据';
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
  networkPage.querySelectorAll('.protocol input,.protocol select,.client-network input,.client-network select').forEach(input => input.disabled = frozen() || hasClient());
  networkPage.querySelectorAll('.server-columns input,.server-columns select,.server-columns button,.server-protocol input,.server-protocol select,.time-panel input,.time-panel select,#station-device-view input,#station-device-view select,#station-device-view button').forEach(input => { if (!input.matches('[data-advanced-trigger]')) input.disabled = frozen() || state.server || hasClient(); });
  if (state.dual) find('access-direct').disabled = true;
  if (find('mode').value !== '顺序转发' && state.receivers.filter(item=>item.role==='远动机').length >= 4) find('add-receiver').disabled = true;
  find('active-channel').disabled = frozen() || hasClient();
  networkPage.querySelectorAll('[data-set-current], [data-remote-time]').forEach(control => { control.disabled = frozen() || hasClient() || state.server; });
  if (masterMode() && state.directLink) {
   const module = state.receivers.find(item => item.role === '主站对点模块' && item.enabled !== false);
   const remote = state.receivers.find(item => item.role === '远动机' && item.enabled !== false);
   const moduleCards = [state.directLink ? module?.directInterface : find('client-card').value].filter(Boolean);
   const remoteCards = (state.directLink ? [remote?.directInterface] : [find('server-card').value, ...(state.dual ? [find('server-card-b').value] : [])]).filter(Boolean);
   const overlap = moduleCards.some(card => remoteCards.includes(card));
   const remoteConflict = overlap || new Set(remoteCards).size !== remoteCards.length;
   networkPage.querySelectorAll('[data-master-conflict]').forEach(note => {
    const item = state.receivers[Number(note.dataset.masterConflict)];
    note.hidden = item?.enabled === false || !(item?.role === '主站对点模块' ? overlap : item?.role === '远动机' && remoteConflict);
   });
  }
  networkPage.querySelectorAll('[data-receiver][data-key]:not([data-key=enabled])').forEach(input => {
   input.disabled ||= state.receivers[Number(input.dataset.receiver)]?.enabled === false;
  });
  networkPage.querySelectorAll('[data-ied-carrier]').forEach(input => {
   input.disabled ||= state.receivers[Number(input.dataset.iedCarrier)]?.enabled === false;
  });
  const useRemoteTime = sharedDevices;
  const remoteTime = directTimeRemote();
  find('time-collapsed-hint').hidden = !useRemoteTime;
  find('sntp-direct-source').hidden = !useRemoteTime;
  find('sntp-manual-fields').hidden = useRemoteTime;
  const source = timeSource(remoteTime), timeIp = source.ip, timeCard = source.card;
  const timePanel = find('station-sntp-settings');
  const timeIpInput = timePanel.querySelector('[data-time-key="sntpIp"]');
  const timeCardInput = timePanel.querySelector('[data-time-card]');
  if (timeIpInput && source.side !== 'other') timeIpInput.value = timeIp;
  if (timeCardInput) timeCardInput.value = timeCard;
  find('sntp-source-name').textContent = remoteTime ? `当前对点${remoteDisplayName(remoteTime)}` : '请先选择远动机';
  find('sntp-source-ip').textContent = timeIp || '待选择接口';
  find('sntp-source-card').textContent = timeCard || '待选择';
  find('sntp-ip').disabled ||= !find('sntp-enabled').checked;
  find('sntp-card').disabled ||= !find('sntp-enabled').checked;
  find('sntp-summary').textContent = find('sntp-enabled').checked ? (useRemoteTime ? timeIp || '待选择远动机接口' : find('sntp-ip').value || '待填写地址') : '未启用';
  if (useRemoteTime) find('sntp-status').textContent = find('sntp-enabled').checked ? '已启用 · 使用远动机 SNTP 对时' : '未启用 · 使用本地时钟';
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
  const settingsMask = ['站内远动校核', '顺序转发'].includes(find('mode').value) && !state.directLink
   ? ({mask: 'settings-ied-mask-a', 'master-mask-b': 'settings-ied-mask-b', 'station-shared-gateway': 'settings-ied-gateway-a'})[element?.id] : undefined;
  if (!state.directLink && element?.id) element = document.querySelector(`[data-shared-field="${element.id}"], [data-station-shared-b="${element.id}"]`) || element;
  if (element) {
   const panel = element.closest('[data-advanced-panel]');
   if (panel?.hidden) document.querySelector(`[data-advanced-trigger][aria-controls="${panel.id}"]`)?.click();
   for (let ancestor = element.parentElement; ancestor; ancestor = ancestor.parentElement)
    if (ancestor.tagName === 'DETAILS') ancestor.open = true;
   element.setAttribute('aria-invalid', 'true'); element.focus();
  }
  render();
  if (settingsMask) {
   openSettings('61850', message); find(settingsMask).focus();
  } else if (element && ['port104', 'asdu104', 'timeout104'].includes(element.id)) {
   openSettings('104', message); find('settings-' + element.id).focus();
  } else if (element === find('ied-summary')) openSettings('61850', message);
  return false;
 }
 function validate() {
  networkPage.querySelectorAll('[aria-invalid]').forEach(input => input.removeAttribute('aria-invalid'));
  if (policy().client && !state.connected) {
   if (!usesDeviceLinks() && !validIp(find('client-ip').value)) return invalid('请填写有效的 104 本机 IP 地址。', find('client-ip'));
   if (!usesDeviceLinks() && !validMask(find('client-mask').value)) return invalid('请填写有效的 104 子网掩码。', find('client-mask'));
   if (!usesDeviceLinks() && find('client-gateway').value && !validIp(find('client-gateway').value)) return invalid('请填写有效的 104 默认网关，或留空。', find('client-gateway'));
   const channels = enabledChannels();
   if (!channels.length)
    return invalid(usesDeviceLinks() ? (find('mode').value === '主厂站自动对点' ? '请启用主站对点模块。' : '请启用至少一台远动机。') : '请至少添加或启用一个 104 通道。', usesDeviceLinks() ? find('add-receiver') : policy().maxChannels === 1
     ? document.querySelector('[data-channel-enable="0"]') : find('channel-add'));
   if (!channels.some(channel => channel.index === state.active))
    return invalid('请至少启用一个 104 通道，并选择已启用的当前通道。', find('active-channel'));
   for (const channel of channels) if (!usesDeviceLinks() && !validIp(channel.ip))
    return invalid(`104 通道 ${channel.index + 1}：请填写有效的 IPv4 地址。`, document.querySelector(`[data-channel-ip="${channel.index}"]`));
   const duplicate = channels.find((channel, index) => channels.some((other, position) => position < index && other.ip === channel.ip));
   if (duplicate && !usesDeviceLinks())
    return invalid('启用的 104 通道不能使用重复的目标 IP。', document.querySelector(`[data-channel-ip="${duplicate.index}"]`));
   for (const id of ['port104', 'asdu104', 'timeout104']) if (!find(id).checkValidity())
    return invalid('请检查 104 端口、公共地址和超时范围。', find(id));
  }
  if ((!policy().server || !state.server) && (!policy().client || !state.connected)) {
   if (policy().server && !state.ieds.some(ied => ied.selected)) return invalid('当前工程没有可模拟的 IED，请检查 SCD 导入。', find('ied-summary'));
   if (!state.directLink) {
    if (policy().client) {
     const stationSwitch = find('mode').value === '站内远动校核';
     const manualSwitch = find('mode').value === '主站模拟预验收';
     if (!validIp(find('client-ip').value)) return invalid(stationSwitch || manualSwitch || masterMode() ? '请填写有效的本机 IP。' : '请填写有效的 104 上行本机 IP。', find('client-ip'));
     if (!validMask(find('client-mask').value)) return invalid(stationSwitch || manualSwitch ? '请填写有效的本机子网掩码。' : '请填写有效的 104 上行子网掩码。', find('client-mask'));
     if (find('client-gateway').value && !validIp(find('client-gateway').value)) return invalid(stationSwitch || manualSwitch ? '请填写有效的本机网关，或留空。' : '请填写有效的 104 上行网关，或留空。', find('client-gateway'));
    }
    if (policy().server && !validMask(find('mask').value)) return invalid('请填写有效的子网掩码。', find('mask'));
    if (policy().server && state.dual && !validMask(find('master-mask-b').value)) return invalid('请填写有效的 B 网子网掩码。', find('master-mask-b'));
    if (policy().server && !['站内远动校核', '顺序转发'].includes(find('mode').value) && state.dual && find('master-gateway-b').value && !validIp(find('master-gateway-b').value)) return invalid('请填写有效的 B 网网关，或留空。', find('master-gateway-b'));
    if (policy().server && find('mode').value!=='站内远动校核' && usesDeviceLinks() && find('station-shared-gateway').value && !validIp(find('station-shared-gateway').value))
     return invalid('请填写有效的默认网关，或留空。', find('station-shared-gateway'));
   }
   const receivers = state.receivers.map((receiver, index) => ({...receiver, index})).filter(receiver => receiver.enabled !== false);
   if (find('mode').value === '站内远动校核' && (!receivers.some(r => r.role === '远动机') || !receivers.some(r => r.role === '监控后台'))) return invalid('站内远动校核需要远动机和监控后台。', find('add-receiver'));
   if (find('mode').value === '主厂站自动对点' && (!receivers.some(r => r.role === '主站对点模块') || !receivers.some(r => r.role === '远动机'))) return invalid('主厂站自动对点需要主站对点模块和远动机。', find('add-receiver'));
   if (!receivers.length) return invalid('请至少启用一个接收设备。', state.receivers.length ? document.querySelector('[data-receiver="0"][data-key="enabled"]') : find('add-receiver'));
   if (find('mode').value === '顺序转发' && state.directLink && !receivers.some(isIedAddressCarrier))
    return invalid('请选择用于模拟 IED 的网卡。', document.querySelector('[data-ied-carrier]:not(:disabled)'));
   if (masterMode() && (receivers.length !== 2 || receivers.filter(r => r.role === '主站对点模块').length !== 1 || receivers.filter(r => r.role === '远动机').length !== 1)) return invalid('主厂站自动对点需要且仅需要一台主站对点模块和一台远动机，请移除其他设备。', document.querySelector('#receivers [data-delete]'));
   for (const receiver of receivers) {
    if (splitStationRemote(receiver)) {
     const field = key => document.querySelector(`[data-receiver="${receiver.index}"][data-key="${key}"]`);
     if (!validIp(receiver.uplinkIp || '')) return invalid(`远动机 ${receiver.index + 1}：请填写有效的 104 上行 IP。`, field('uplinkIp'));
     if (state.directLink) {
      if (!receiver.uplinkInterface) return invalid(`远动机 ${receiver.index + 1}：请选择 104 上行网卡。`, field('uplinkInterface'));
      if (!validIp(receiver.uplinkLocalIp || '')) return invalid(`远动机 ${receiver.index + 1}：请填写有效的上行本机 IP。`, field('uplinkLocalIp'));
      if (!validMask(receiver.uplinkMask || '')) return invalid(`远动机 ${receiver.index + 1}：请填写有效的上行子网掩码。`, field('uplinkMask'));
      if (receiver.uplinkGateway && !validIp(receiver.uplinkGateway)) return invalid(`远动机 ${receiver.index + 1}：请填写有效的上行网关，或留空。`, field('uplinkGateway'));
      const number = ip => ip.split('.').reduce((value, part) => (value * 256 + Number(part)) >>> 0, 0);
      if ((number(receiver.uplinkIp) & number(receiver.uplinkMask)) !== (number(receiver.uplinkLocalIp) & number(receiver.uplinkMask)) || receiver.uplinkIp === receiver.uplinkLocalIp) return invalid('104 上行设备 IP 与本机 IP 须不同且在同一网段。', field('uplinkLocalIp'));
     }
    }
    for (const key of state.dual && deviceHas61850(receiver) ? ['ip', 'ipB'] : ['ip']) if (!validIp(receiver[key]))
     return invalid(`接收设备 ${receiver.index + 1}：请填写有效的${key === 'ipB' ? ' B 网' : ''}设备 IP。`, document.querySelector(`[data-receiver="${receiver.index}"][data-key="${key}"]`));
    if (state.directLink && !receiver.directInterface)
     return invalid(`接收设备 ${receiver.index + 1}：请选择直连网卡。`, document.querySelector(`[data-receiver="${receiver.index}"][data-key="directInterface"]`));
    if (state.directLink) {
     const field = key => document.querySelector(`[data-receiver="${receiver.index}"][data-key="${key}"]`);
     if (!validMask(receiver.localMask || '')) return invalid(`设备 ${receiver.index + 1}：请填写有效的子网掩码。`, field('localMask'));
     if (receiver.gateway && !validIp(receiver.gateway)) return invalid(`设备 ${receiver.index + 1}：请填写有效的默认网关，或留空。`, field('gateway'));
     const number = ip => ip.split('.').reduce((value, part) => (value * 256 + Number(part)) >>> 0, 0);
     if (isIedAddressCarrier(receiver)) {
      const carrier = receivers.find(isIedAddressCarrier);
      if (carrier?.index === receiver.index) {
       const iedAddresses = new Set();
       const localAddresses = receivers.flatMap(item => splitStationRemote(item) ? [item.uplinkLocalIp, ...(isIedAddressCarrier(item)?[]:[item.localIp])] : isIedAddressCarrier(item) ? [] : [item.localIp]);
       for (const ied of state.ieds.filter(item => item.selected)) {
        if (!validIp(ied.ip || '')) return invalid(`IED ${ied.name}：请检查服务 IP。`, find('ied-summary'));
        if (iedAddresses.has(ied.ip)) return invalid(`IED ${ied.name} 的服务 IP 与其他 IED 重复。`, find('ied-summary'));
        iedAddresses.add(ied.ip);
        const peer=receivers.find(item=>deviceHas61850(item)&&item.ip===ied.ip);
        if (peer) return invalid(`${peer.role} IP 与 IED ${ied.name} 的服务 IP 不能相同。`, document.querySelector(`[data-receiver="${peer.index}"][data-key="ip"]`));
        if (localAddresses.includes(ied.ip)) return invalid(`IED ${ied.name} 的服务 IP 与其他本机 IP 重复。`, find('ied-summary'));
        if (find('mode').value !== '顺序转发' && (number(receiver.ip) & number(receiver.localMask)) !== (number(ied.ip) & number(receiver.localMask)))
         return invalid(`IED ${ied.name}（${ied.ip}）与${receiver.role} IP 不在同一网段。`, field('ip'));
       }
      }
     } else {
      if (!validIp(receiver.localIp || '')) return invalid(`设备 ${receiver.index + 1}：请填写有效的本机 IP。`, field('localIp'));
      if ((number(receiver.ip) & number(receiver.localMask)) !== (number(receiver.localIp) & number(receiver.localMask)))
       return invalid(`设备 ${receiver.index + 1}：设备 IP 和本机 IP 须在同一网段。`, field('localIp'));
      if (receiver.ip === receiver.localIp) return invalid(`设备 ${receiver.index + 1}：设备 IP 和本机 IP 不能相同。`, field('localIp'));
     }
    }
   }
   if (policy().server && !state.directLink) {
    const addresses = new Set();
    for (const ied of state.ieds.filter(item => item.selected)) {
     for (const [key, label] of state.dual ? [['ip','A 网'],['ipB','B 网']] : [['ip','']]) {
      const ip = ied[key];
      if (!validIp(ip || '')) return invalid(`IED ${ied.name}：请检查${label}服务 IP。`, find('ied-summary'));
      if (addresses.has(ip) || (policy().client && ip === find('client-ip').value)) return invalid(`IED ${ied.name} 的服务 IP 与其他本机地址重复。`, find('ied-summary'));
      addresses.add(ip);
      const peer=receivers.find(receiver=>deviceHas61850(receiver)&&receiver[key]===ip);
      if (peer) return invalid(`${peer.role}${label} IP 与 IED ${ied.name} 的服务 IP 不能相同。`, document.querySelector(`[data-receiver="${peer.index}"][data-key="${key}"]`));
     }
    }
   }
   if (find('mode').value === '站内远动校核') {
    const remotes = receivers.filter(splitStationRemote);
    const duplicateUplink = remotes.find((receiver, index) => remotes.some((other, position) => position < index && other.uplinkIp === receiver.uplinkIp));
    if (duplicateUplink) return invalid('远动机的 104 上行 IP 不能重复。', document.querySelector(`[data-receiver="${duplicateUplink.index}"][data-key="uplinkIp"]`));
   }
   if (!state.directLink && policy().client) {
    const peer=receivers.find(item=>deviceHas104(item)&&(splitStationRemote(item)?item.uplinkIp:item.ip)===find('client-ip').value);
    if (peer) return invalid('104 设备 IP 与本机 IP 不能相同。', document.querySelector(`[data-receiver="${peer.index}"][data-key="${splitStationRemote(peer)?'uplinkIp':'ip'}"]`));
   }
   if (usesDeviceLinks() && find('mode').value !== '顺序转发' && receivers.filter(receiver => receiver.role === '远动机').length > 4)
    return invalid('最多选择四台远动机建立 104 连接。', find('add-receiver'));
   const duplicate = receivers.find((receiver, index) => receivers.some((other, position) => position < index && other.ip === receiver.ip));
   if (duplicate) return invalid('接收设备 IP 不能重复。', document.querySelector(`[data-receiver="${duplicate.index}"][data-key="ip"]`));
   const duplicateB = state.dual && receivers.find((receiver, index) => deviceHas61850(receiver) && receivers.some((other, position) => position < index && deviceHas61850(other) && other.ipB === receiver.ipB));
   if (duplicateB) return invalid('接收设备 B 网 IP 不能重复。', document.querySelector(`[data-receiver="${duplicateB.index}"][data-key="ipB"]`));
   const duplicateLocal = state.directLink && receivers.find((receiver, index) => !isIedAddressCarrier(receiver) && receivers.some((other, position) => position < index && !isIedAddressCarrier(other) && other.localIp === receiver.localIp));
   if (duplicateLocal) return invalid('各设备的本机 IP 不能重复。', document.querySelector(`[data-receiver="${duplicateLocal.index}"][data-key="localIp"]`));
   const duplicateCard = state.directLink && receivers.find((receiver, index) => receivers.some((other, position) => position < index && other.directInterface === receiver.directInterface));
   if (duplicateCard) return invalid('直连设备须分别使用不同网卡。', document.querySelector(`[data-receiver="${duplicateCard.index}"][data-key="directInterface"]`));
   if (state.directLink && find('mode').value === '站内远动校核') {
    const downCards = receivers.map(r => r.directInterface), downIps = receivers.filter(r => !isIedAddressCarrier(r)).map(r => r.localIp);
    for (const remote of receivers.filter(splitStationRemote)) {
     const field = key => document.querySelector(`[data-receiver="${remote.index}"][data-key="${key}"]`);
     if (downCards.includes(remote.uplinkInterface) || receivers.some(r => r !== remote && splitStationRemote(r) && r.uplinkInterface === remote.uplinkInterface)) return invalid('104 上行与其他直连接口须使用不同网卡。', field('uplinkInterface'));
     if (downIps.includes(remote.uplinkLocalIp) || receivers.some(r => r !== remote && splitStationRemote(r) && r.uplinkLocalIp === remote.uplinkLocalIp)) return invalid('各直连接口的本机 IP 不能重复。', field('uplinkLocalIp'));
    }
   }
   if (usesDeviceLinks() && find('sntp-enabled').checked) {
    const remote = directTimeRemote();
    const source = timeSource(remote);
    if (!source.side) return invalid('启用 SNTP 对时时，请选择对时来源。', document.querySelector('[data-time-key="sntpSide"]'));
    if (!validIp(source.ip)) return invalid('请填写有效的对时 IP。', document.querySelector('[data-time-key="sntpIp"]'));
    if (!source.card) return invalid('请选择对时使用的本机网卡。', document.querySelector('[data-time-key="sntpCard"]') || document.querySelector('[data-remote-time]'));
   }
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
  startup.detail = '正在设置所选网卡和网络地址…';
  if (policy().server && !state.server) startup.server = 'applying';
  render(); await delay(850); if (!current()) return;
  if (policy().server && !state.server) {
   startup.server = 'starting';
   startup.detail = (!state.directLink || usesDeviceLinks()) && find('sntp-enabled').checked ? '正在完成首次对时并启动 61850 服务…' : '网络准备完成，正在启动 61850 服务…';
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
  if (!policy().server && find('sntp-enabled').checked) {
   startup.detail = '正在使用远动机 SNTP 对时…';
   render(); await delay(850); if (!current()) return;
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
 function start() {
  if (frozen()) return;
  if (servicesReady()) { enterSimulation(); return; }
  if (!validate()) return;
  startup.editing = false;
  startup.busy = true; startup.pendingNavigation = true;
  const generation = ++startup.generation;
  enabledChannels().forEach(channel => {
   if (startup.channels[channel.index] !== 'connected') startup.channels[channel.index] = 'waiting';
  });
  saveDraft(false);
  render(); void establish(generation);
 }
 function reset() {
  if (state.running || sim.paused) return;
  ++startup.generation; startup.busy = false; startup.pendingNavigation = false;
  startup.failureConsumed = false; startup.phase = 'idle'; startup.detail = ''; startup.editing = false;
  startup.channels.fill('idle'); startup.server = 'idle'; state.connected = false; state.server = false;
  startup.connectedAt.fill(''); startup.errors.fill(''); startup.attemptedEndpoint.fill(''); startup.serverStartedAt = ''; startup.serverError = '';
  if (serviceDetails.open) serviceDetails.close();
  if (state.active >= policy().maxChannels) state.active = 0;
  renderChannels(); renderReceivers(); renderIeds(); updateConnection(); render();
 }
 const protocolMenus = [find('client-protocol'), find('server-protocol')];
 document.addEventListener('click', event => {
  for (const menu of protocolMenus) if (menu.open && !menu.contains(event.target)) menu.open = false;
 }, true);
 for (const menu of protocolMenus) menu.addEventListener('keydown', event => {
  if (event.key === 'Escape' && menu.open) {
   event.preventDefault(); menu.open = false; menu.querySelector('summary').focus();
  }
 });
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
  const input = failed ? (find('mode').value === '站内远动校核' ? document.querySelector(`[data-key="uplinkIp"]`) : document.querySelector(`[data-channel-ip="${failed.index}"]`)) : find('mask');
  for (let ancestor = input.parentElement; ancestor; ancestor = ancestor.parentElement)
   if (ancestor.tagName === 'DETAILS') ancestor.open = true;
  input.focus();
 };
 find('channel-reset').onclick = reset;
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
 const modeDevices = new Map();
 const defaultDevices = mode => {
  const remote = {role:'远动机', ip:'192.0.2.21', ipB:'198.51.100.21', enabled:true};
  const backend = {role:'监控后台', ip:'198.51.100.30', ipB:'198.51.100.31', enabled:true};
  if (mode === '主站模拟预验收') return [{...remote, ip:'203.0.113.21'}];
  if (mode === '主厂站自动对点') return [{role:'主站对点模块', ip:'203.0.113.21', ipB:'', enabled:true}, remote];
  return [remote, backend];
 };
 // Each example mode keeps its own editable device list during the review session.
 const initialMode=find('mode').value;
 if (initialMode==='主厂站自动对点') {
  if (state.receivers.length!==2 || !state.receivers.some(r=>r.role==='主站对点模块') || !state.receivers.some(r=>r.role==='远动机')) state.receivers=defaultDevices(initialMode);
 } else if (initialMode==='主站模拟预验收') {
  state.receivers=state.receivers.filter(r=>r.role==='远动机');
  if (!state.receivers.length) state.receivers=defaultDevices(initialMode);
 } else {
  state.receivers=state.receivers.filter(r=>r.role!=='主站对点模块');
  if (!state.receivers.some(r=>r.role==='远动机') || !state.receivers.some(r=>r.role==='监控后台')) state.receivers=defaultDevices(initialMode);
 }
 state.receivers.filter(r => r.role === '远动机' || r.role === '监控后台' || r.role === '主站对点模块').forEach(r => { r.enabled = true; });
 initializeDirectReceivers();
 if (find('client-ip').value === find('service-ip').value) find('client-ip').value = '203.0.113.10';
 syncDeviceLinks(); renderReceivers();
 find('mode').addEventListener('change', () => {
  if (startup.lastMode === find('mode').value) return;
  modeDevices.set(startup.lastMode, {receivers: structuredClone(state.receivers), active: state.active, sntp: find('sntp-enabled').checked});
  startup.lastMode = find('mode').value;
  const saved = modeDevices.get(startup.lastMode);
  state.receivers = saved ? structuredClone(saved.receivers) : defaultDevices(startup.lastMode);
  state.active = saved?.active ?? 0;
  if (!policy().server) state.dual = false;
  find('sntp-enabled').checked = saved?.sntp ?? false;
  initializeDirectReceivers();
  if (policy().client && policy().server && find('client-ip').value === find('service-ip').value) find('client-ip').value = '203.0.113.10';
  syncDeviceLinks(); setDual(state.dual); reset();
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
