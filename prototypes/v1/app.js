'use strict';
const $=s=>document.querySelector(s), $$=s=>[...document.querySelectorAll(s)];
const escapeHtml=value=>String(value).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const pages=[['import','数据导入'],['validation','静态校验'],['network','通道建立'],['simulation','数据模拟'],['report','查看报告']];
const state={connected:false,server:false,dual:false,directLink:false,directLinkVisited:false,active:0,channels:[{enabled:true,ip:'192.0.2.21'},{enabled:true,ip:'198.51.100.22'},{enabled:false,ip:''},{enabled:false,ip:''}],receivers:[{role:'远动机',ip:'192.0.2.21',ipB:''},{role:'监控后台',ip:'198.51.100.30',ipB:''}],ieds:[{name:'C_B5011X',ip:'192.0.2.11',ipB:'198.51.100.11',selected:true},{name:'C_G4500X',ip:'192.0.2.12',ipB:'198.51.100.12',selected:true},{name:'C_M5001',ip:'192.0.2.13',ipB:'198.51.100.13',selected:true}],validated:false,running:false,results:[],logs:[],tab:'站内远动校核'};
const fileData=[{name:'SCD',desc:'SCD 相关数据文件',file:'示例变电站.scd',counts:[60552,12194,0,2000],loaded:true},{name:'RCD',desc:'RCD 相关数据文件',file:'示例远动配置.rcd',counts:[4028,389,181,0],loaded:true},{name:'主站点表',desc:'主站点信息数据文件',file:'500kV 示例站点表.xlsx',counts:[4100,393,181,0],loaded:true},{name:'CIME',desc:'CIME 相关数据文件',file:'尚未选择文件',counts:[0,0,0,0],loaded:false}];
const pointNames=['全站事故总信号','1号主变5011开关合位','1号主变5011开关分位','5011开关控制回路断线','5011开关储能未完成','5011 A相开关位置','5011 B相开关位置','5011 C相开关位置','5011-1刀闸位置','5011-2刀闸位置','5011保护装置告警','5011测控装置通信中断'];
let timer=null,toastTimer=null,selectedFile=0;
function toast(text){$('#toast').textContent=text;$('#toast').hidden=false;clearTimeout(toastTimer);toastTimer=setTimeout(()=>$('#toast').hidden=true,3500)}
function log(text,category='log.sim'){state.logs.unshift(`${new Date().toLocaleTimeString('zh-CN')}　${text}`);$('#event-count').textContent=state.logs.length+' 条';$('#events').innerHTML=state.logs.slice(0,30).map(x=>`<p>${escapeHtml(x)}</p>`).join('');$('#global-status').textContent=`● ${text}`;document.dispatchEvent(new CustomEvent('prototype-operation-log',{detail:{text,category}}))}
function modal(title,html){$('#dialog-title').textContent=title;$('#dialog-content').innerHTML=html;$('#dialog').showModal()}
$('#close-dialog').onclick=()=>$('#dialog').close();$('#dialog').addEventListener('click',e=>{if(e.target===$('#dialog'))$('#dialog').close()});
$('#nav').innerHTML=pages.map(([key,name],i)=>`<button class="nav-button" data-go="${key}"><span class="step" aria-hidden="true">${i+1}</span><span class="nav-label">${name}</span></button>`).join('');
function navigate(page){if(!pages.some(([key])=>key===page))page='network';$$('.page').forEach(el=>el.hidden=el.id!==`page-${page}`);$$('.nav-button').forEach(el=>{el.classList.toggle('active',el.dataset.go===page);if(el.dataset.go===page)el.setAttribute('aria-current','page');else el.removeAttribute('aria-current')});history.replaceState(null,'',`#${page}`);if(page==='report')renderReport();document.dispatchEvent(new CustomEvent('prototype-navigation',{detail:{page}}))}
document.addEventListener('click',e=>{const button=e.target.closest('[data-go]');if(button)navigate(button.dataset.go)});
function renderChannels(){
 $('#channels').innerHTML=state.channels.map((ch,i)=>`<div class="channel-row" data-channel-row="${i}"><div class="row"><label><input type="checkbox" data-channel-enable="${i}" ${ch.enabled?'checked':''} ${state.connected?'disabled':''}>远动机 ${i+1}</label><span data-channel-status="${i}" class="muted ${state.connected&&ch.enabled?'good':''}">${state.connected&&ch.enabled?'已连接（模拟）':'未连接'}</span></div><input type="text" aria-label="远动机 ${i+1} IP" data-channel-ip="${i}" value="${escapeHtml(ch.ip)}" placeholder="填写远动机 IP 地址" ${!ch.enabled||state.connected?'disabled':''}></div>`).join('');
 $('#channel-count').textContent=`${state.channels.filter(x=>x.enabled).length} / 4 已启用`;
 $('#active-channel').innerHTML=state.channels.map((ch,i)=>`<option value="${i}" ${!ch.enabled?'disabled':''} ${state.active===i?'selected':''}>远动机 ${i+1}</option>`).join('');$('#active-channel').disabled=state.connected;
}
$('#channels').addEventListener('change',e=>{if(e.target.dataset.channelEnable!==undefined){const i=+e.target.dataset.channelEnable;state.channels[i].enabled=e.target.checked;if(!state.channels[state.active]?.enabled)state.active=state.channels.findIndex(x=>x.enabled);renderChannels()} });
$('#channels').addEventListener('input',e=>{if(e.target.dataset.channelIp!==undefined)state.channels[+e.target.dataset.channelIp].ip=e.target.value});
$('#active-channel').onchange=e=>{state.active=+e.target.value;updateSubtitle()};
function validIp(ip){const parts=ip.split('.');return parts.length===4&&parts.every(p=>/^\d{1,3}$/.test(p)&&String(Number(p))===p&&+p<=255)&&+parts[0]>0&&+parts[0]<224}
function validMask(value){const parts=value.split('.');if(parts.length!==4||parts.some(p=>!/^\d{1,3}$/.test(p)||String(Number(p))!==p||+p>255))return false;const bits=parts.map(p=>(+p).toString(2).padStart(8,'0')).join('');return /^1+0*$/.test(bits)}
function updateConnection(){ $('#connect104').textContent=state.connected?'断开全部连接':'保存并连接';$('#start-server').textContent=state.server?'停止服务':'▷ 保存并启动';$('#connection-status').textContent=`104 ${state.connected?'已连接 · 当前远动机 '+(state.active+1):'未连接'}　|　61850 ${state.server?'运行中':'未启动'}`;$('#sntp-status').textContent=$('#sntp-enabled').checked?(state.server?'模拟对时成功 · '+$('#sntp-card').value:'待启动对时'):'未启用 · 使用本地时钟';updateSubtitle();document.dispatchEvent(new Event('prototype-connection-change'))}
$('#connect104').onclick=()=>{if(state.running)return toast('请先暂停模拟对点');if(!state.connected){const enabled=state.channels.filter(x=>x.enabled);if(!enabled.length||state.active<0)return toast('至少启用一路并选择当前通道');if(enabled.some(x=>!validIp(x.ip)))return toast('请填写有效的远动机 IPv4 地址');if(new Set(enabled.map(x=>x.ip)).size!==enabled.length)return toast('远动机 IP 地址不能重复');if(!$('#port104').checkValidity()||!$('#asdu104').checkValidity()||!$('#timeout104').checkValidity())return toast('请检查协议参数范围')}state.connected=!state.connected;$$('.protocol input,.protocol select').forEach(x=>x.disabled=state.connected);renderChannels();updateConnection();log(state.connected?'104 已模拟连接，当前通道：远动机 '+(state.active+1):'104 全部通道已断开','log.comm');saveDraft()};
function usesDeviceLinks(){ return true; }
function enabled104Remotes(){ return state.receivers.filter(r=>r.enabled!==false&&r.role===($('#mode').value==='主厂站自动对点'?'主站对点模块':'远动机')); }
function enabledTimeRemotes(){ return state.receivers.filter(r=>r.enabled!==false&&r.role==='远动机'); }
function deviceHas61850(r){ return $('#mode').value!=='主站模拟预验收' && r.role!=='主站对点模块'; }
function splitStationRemote(r){ return $('#mode').value==='站内远动校核'&&r.role==='远动机'; }
function masterMode(){ return $('#mode').value==='主厂站自动对点'; }
function isIedAddressCarrier(r){ const carrier=state.receivers.findIndex(item=>item.enabled!==false&&deviceHas61850(item)&&($('#mode').value!=='顺序转发'||item.iedCarrier));return deviceHas61850(r)&&carrier>=0&&(r.index===undefined?state.receivers[carrier]===r:r.index===carrier); }
function deviceHas104(r){ return $('#mode').value==='主厂站自动对点'?r.role==='主站对点模块':$('#mode').value!=='顺序转发'&&r.role==='远动机'; }
function remoteDisplayName(remote){ const matches=state.receivers.filter(r=>r.role==='远动机'); return '远动机'+(matches.length>1?' '+(matches.indexOf(remote)+1):''); }
function directTimeRemote(){ const remotes=enabledTimeRemotes(); return ($('#mode').value==='站内远动校核'||$('#mode').value==='主站模拟预验收'?enabled104Remotes()[state.active]:remotes[0])||null; }
function initializeDirectReceivers(){
 const initializeCarrier=$('#mode').value==='顺序转发'&&!state.receivers.some(r=>typeof r.iedCarrier==='boolean');
 const firstCarrier=initializeCarrier?state.receivers.findIndex(r=>r.enabled!==false&&deviceHas61850(r)):-1;
 state.receivers.forEach((r,i)=>{
  if(initializeCarrier) r.iedCarrier=i===firstCarrier;
  if(r.directInterface===undefined) r.directInterface=i===0?'以太网 1 · eth0':i===1?'以太网 2 · eth1':'';
  if(r.localIp===undefined) r.localIp=validIp(r.ip)?r.ip.split('.').slice(0,3).join('.')+'.10':'';
  if(r.localMask===undefined) r.localMask='255.255.255.0';
  if(r.gateway===undefined) r.gateway='';
  if(splitStationRemote(r)){
   if(r.uplinkIp===undefined) r.uplinkIp=i===0?'203.0.113.21':'';
   if(r.uplinkInterface===undefined) r.uplinkInterface=i===0?'以太网 3 · eth2':'';
   if(r.uplinkLocalIp===undefined) r.uplinkLocalIp=i===0?'203.0.113.10':'';
   if(r.uplinkMask===undefined) r.uplinkMask='255.255.255.0';
   if(r.uplinkGateway===undefined) r.uplinkGateway='';
   if(r.sntpSide===undefined) r.sntpSide='';
  }
 });
}
function syncDeviceLinks(preferredRemote){
 if(!usesDeviceLinks()) return;
 const remotes=enabled104Remotes();
 state.channels=Array.from({length:4},(_,i)=>({enabled:i<remotes.length,ip:(remotes[i]&&splitStationRemote(remotes[i])?remotes[i].uplinkIp:remotes[i]?.ip)||''}));
 if(preferredRemote) state.active=remotes.includes(preferredRemote)?remotes.indexOf(preferredRemote):(remotes.length?0:-1);
 if(!state.channels[state.active]?.enabled) state.active=state.channels.findIndex(c=>c.enabled);
 if(remotes[0]&&!splitStationRemote(remotes[0])&&state.directLink) {
  $('#client-card').value=state.directLink?(remotes[0].directInterface||''):$('#server-card').value;
  $('#client-ip').value=state.directLink?(remotes[0].localIp||''):$('#service-ip').value;
  $('#client-mask').value=state.directLink?(remotes[0].localMask||''):$('#mask').value;
  $('#client-gateway').value=state.directLink?(remotes[0].gateway||''):$('#station-shared-gateway').value;
 }
 renderChannels();
}
function renderStationRemoteFields(r,i,cards,locked){
 const disabled=locked?'disabled':'';
 const input=(key,label,placeholder='')=>`<label class="${['uplinkIp','ip','ipB'].includes(key)?`device-address ${state.dual&&key!=='uplinkIp'?'dual-address':''}`:''}">${label}<input data-receiver="${i}" data-key="${key}" value="${escapeHtml(r[key]||'')}" placeholder="${placeholder}" ${disabled}></label>`;
 const nic=(key)=>`<label class="${key==='directInterface'?'receiver-nic-wide':''}">本机网卡<select data-receiver="${i}" data-key="${key}" ${disabled}><option value="">请选择网卡</option>${cards.map(card=>`<option value="${escapeHtml(card)}" ${r[key]===card?'selected':''}>${escapeHtml(card.split(' · ').reverse().join(' · '))}</option>`).join('')}</select></label>`;
 const advanced=(mask,gateway,side,key)=>`<div class="device-advanced-panel" id="network-advanced-${i}-${key}" data-advanced-panel hidden><strong class="device-advanced-title">${side}</strong><div class="form-grid">${input(mask,'子网掩码')}${input(gateway,'默认网关（选填）','可留空')}</div></div>`;
 const advancedButton=(side,key)=>`<button type="button" class="device-advanced-button" data-advanced-trigger aria-expanded="false" aria-controls="network-advanced-${i}-${key}">${side} · 掩码与网关 <span aria-hidden="true">⌄</span></button>`;
 const dual=!state.directLink&&state.receivers.find(item=>item.role==='远动机')===r?`<div class="segmented master-device-dual" aria-label="61850 网络"><button type="button" data-master-dual="false" aria-pressed="${!state.dual}" class="${!state.dual?'selected':''}" ${disabled}>单网</button><button type="button" data-master-dual="true" aria-pressed="${state.dual}" class="${state.dual?'selected':''}" ${disabled}>双网</button></div>`:'';
 return `<div class="device-legs"><div class="device-leg"><div class="device-leg-title"><strong>104 上行</strong><span>连接远动机</span></div><div class="form-grid receiver-fields">${input('uplinkIp','远动机上行 IP','填写 104 上行 IP')}${state.directLink?`${nic('uplinkInterface')}${input('uplinkLocalIp','本机 IP','填写本机上行 IP')}`:''}</div></div><div class="device-leg"><div class="device-leg-title master-device-title"><strong>61850 下行</strong><span>接收模拟 IED 数据</span>${dual}</div><div class="form-grid receiver-fields">${input('ip',state.dual?'远动机 A 网 IP':'远动机下行 IP','填写 61850 下行 IP')}${state.dual?input('ipB','远动机 B 网 IP','填写 B 网设备 IP'):''}${state.directLink?`${nic('directInterface')}${isIedAddressCarrier(r)?'':input('localIp','本机 IP','填写本机 IP')}`:''}</div><p class="master-network-hint" data-ied-peer="${i}" aria-live="polite"></p></div></div>${state.directLink?`<div class="device-advanced"><div class="device-advanced-controls">${advancedButton('104 上行','uplink')}${advancedButton('61850 下行','downlink')}</div>${advanced('uplinkMask','uplinkGateway','104 上行','uplink')}${advanced('localMask','gateway','61850 下行','downlink')}</div>`:''}`;
}
function render61850DeviceFields(r,i,cards,locked){
 const disabled=locked?'disabled':'';
 const input=(key,label,placeholder='')=>`<label class="${['ip','ipB'].includes(key)?`device-address ${state.dual?'dual-address':''}`:''}">${label}<input data-receiver="${i}" data-key="${key}" value="${escapeHtml(r[key]||'')}" placeholder="${placeholder}" ${disabled}></label>`;
 const card=`<label class="${isIedAddressCarrier(r)?'receiver-nic-wide':''}">本机网卡<select data-receiver="${i}" data-key="directInterface" ${disabled}><option value="">请选择网卡</option>${cards.map(item=>`<option value="${escapeHtml(item)}" ${r.directInterface===item?'selected':''}>${escapeHtml(item.split(' · ').reverse().join(' · '))}</option>`).join('')}</select></label>`;
 return `<div class="device-leg monitor-leg"><div class="device-leg-title"><strong>61850 接入</strong><span>接收模拟 IED 数据</span></div><div class="form-grid receiver-fields">${input('ip',state.dual?`${r.role} A 网 IP`:`${r.role} IP`,`填写${r.role} IP`)}${state.dual?input('ipB',`${r.role} B 网 IP`,'填写 B 网设备 IP'):''}${state.directLink?`${card}${isIedAddressCarrier(r)?'':input('localIp','本机 IP','填写本机 IP')}`:''}</div><p class="master-network-hint" data-ied-peer="${i}" aria-live="polite"></p></div>${state.directLink?`<div class="device-advanced monitor-advanced"><div class="device-advanced-controls"><button type="button" class="device-advanced-button" data-advanced-trigger aria-expanded="false" aria-controls="network-advanced-${i}-monitor">61850 接入 · 掩码与网关 <span aria-hidden="true">⌄</span></button></div><div class="device-advanced-panel" id="network-advanced-${i}-monitor" data-advanced-panel hidden><strong class="device-advanced-title">61850 接入</strong><div class="form-grid">${input('localMask','子网掩码')}${input('gateway','默认网关（选填）','可留空')}</div></div></div>`:''}`;
}
function renderMasterDeviceFields(r,i,cards,locked){
 const disabled=locked?'disabled':'', isRemote=r.role==='远动机';
 const field=(key,label,placeholder='')=>`<label class="${key==='ip'&&(!isRemote||!state.dual)?'device-address':''}">${label}<input data-receiver="${i}" data-key="${key}" value="${escapeHtml(r[key]||'')}" placeholder="${placeholder}" ${disabled}></label>`;
 const sharedInput=(id,label,placeholder='')=>`<label>${label}<input data-shared-field="${id}" value="${escapeHtml($('#'+id).value)}" placeholder="${placeholder}" ${disabled}></label>`;
 const directSelect=`<label class="${isRemote?'receiver-nic-wide':''}">本机网卡<select data-receiver="${i}" data-key="directInterface" ${disabled}><option value="">请选择网卡</option>${cards.map(card=>`<option value="${escapeHtml(card)}" ${r.directInterface===card?'selected':''}>${escapeHtml(card.split(' · ').reverse().join(' · '))}</option>`).join('')}</select></label>`;
 const network=state.directLink?`${directSelect}${isRemote?'':field('localIp','本机 IP','填写本机 IP')}`:'';
 const advancedFields=state.directLink?`${field('localMask','子网掩码')}${field('gateway','默认网关（选填）','可留空')}`:isRemote?`${sharedInput('mask',state.dual?'A 网子网掩码':'子网掩码')}${sharedInput('station-shared-gateway',state.dual?'A 网网关（选填）':'网关（选填）','可留空')}${state.dual?`${sharedInput('master-mask-b','B 网子网掩码')}${sharedInput('master-gateway-b','B 网网关（选填）','可留空')}`:''}`:`${sharedInput('client-mask','子网掩码')}${sharedInput('client-gateway','默认网关（选填）','可留空')}`;
 const side=isRemote?'61850 接入':'104 连接', id=`network-advanced-${i}-master`;
 const dual=isRemote&&!state.directLink?`<div class="segmented master-device-dual" aria-label="61850 网络"><button type="button" data-master-dual="false" aria-pressed="${!state.dual}" class="${!state.dual?'selected':''}" ${disabled}>单网</button><button type="button" data-master-dual="true" aria-pressed="${state.dual}" class="${state.dual?'selected':''}" ${disabled}>双网</button></div>`:'';
 return `<div class="device-leg"><div class="device-leg-title master-device-title"><strong>${side}</strong><span>${isRemote?'接收模拟 IED 数据':'接收主站点位'}</span>${dual}</div><div class="form-grid receiver-fields">${field('ip',isRemote?(state.dual?'远动机 A 网 IP':'远动机 IP'):'主站对点模块 IP','填写设备 IP')}${isRemote&&state.dual?field('ipB','远动机 B 网 IP','填写 B 网设备 IP'):''}${network}</div><p class="master-card-conflict" data-master-conflict="${i}" role="alert" hidden>所选网卡与另一连接重复，请更换网卡。</p>${isRemote&&!state.directLink?'<p class="master-network-hint" id="master-network-hint" aria-live="polite"></p>':''}</div><div class="device-advanced monitor-advanced"><div class="device-advanced-controls"><button type="button" class="device-advanced-button" data-advanced-trigger aria-expanded="false" aria-controls="${id}">${side} · 掩码与网关 <span aria-hidden="true">⌄</span></button></div><div class="device-advanced-panel" id="${id}" data-advanced-panel hidden><strong class="device-advanced-title">${side}</strong><div class="form-grid">${advancedFields}</div>${isRemote&&!state.directLink?'<p class="master-route-note">网关用于跨网段路由；实际访问需现场网络具备相应路由。</p>':''}</div></div>`;
}
function updateIedNetworkHints(){
 const ieds=state.ieds.filter(ied=>ied.selected);
 const number=ip=>ip.split('.').reduce((value,part)=>(value*256+Number(part))>>>0,0);
 function textFor(remote){
  const sides=state.dual?[['A 网','ip','mask'],['B 网','ipB','master-mask-b']]:[['','ip','mask']];
  const parts=sides.map(([label,key,maskId])=>{const ip=remote?.[key]||'',mask=state.directLink?(remote?.localMask||''):$('#'+maskId).value,addresses=ieds.map(ied=>ied[key]||'');if(!validIp(ip)||!validMask(mask)||addresses.some(address=>!validIp(address)))return `${label?label+'：':''}地址待检查`;const different=addresses.filter(address=>(number(address)&number(mask))!==(number(ip)&number(mask))).length;return `${label?label+'：':''}${different?`${different} 台 IED 地址跨网段，需确认双向路由`:'IED 与设备地址同网段'}`});
  let text=ieds.length?'按所填掩码估算：'+parts.join('；'):'尚未选择模拟 IED';
  if(state.directLink&&remote&&!isIedAddressCarrier(remote)&&validIp(remote.localIp||'')&&validMask(remote.localMask||'')&&ieds.some(ied=>validIp(ied.ip||'')&&(number(ied.ip)&number(remote.localMask))===(number(remote.localIp)&number(remote.localMask))))text+='；多网卡网段重叠，需确认路由';
  return text;
 }
 const hint=$('#master-network-hint');if(hint)hint.textContent=textFor(state.receivers.find(r=>r.role==='远动机'&&r.enabled!==false));
 $$('[data-ied-peer]').forEach(item=>{item.textContent=textFor(state.receivers[Number(item.dataset.iedPeer)])});
}
function renderReceivers(){
 $('#receiver-count').textContent=`${state.receivers.length} 台`;
 const remotes=enabled104Remotes();
 $('#receivers').innerHTML=state.receivers.map((r,i)=>{
  const enabled=r.enabled!==false, locked=state.server||state.connected||!enabled;
  const cards=['以太网 1 · eth0','以太网 2 · eth1','以太网 3 · eth2','以太网 4 · eth3'];
  const sameRole=state.receivers.filter(item=>item.role===r.role);
  const roleNumber=sameRole.length>1?' '+(state.receivers.slice(0,i+1).filter(item=>item.role===r.role).length):'';
  const activeIndex=remotes.indexOf(r);
  const currentChoice=r.role==='远动机'&&remotes.length>1&&activeIndex>=0?(activeIndex===state.active?'<span class="current-device-badge">当前对点</span>':`<button type="button" class="set-current-device" data-set-current="${i}" ${locked?'disabled':''}>设为当前对点</button>`):'';
  const timeChoice=r===directTimeRemote()?`<label class="remote-time-choice" title="启用 SNTP 对时"><input type="checkbox" data-remote-time ${$('#sntp-enabled').checked?'checked':''} ${locked?'disabled':''}>SNTP 对时</label>`:'';
  const carrierChoice=$('#mode').value==='顺序转发'&&state.directLink?`<label class="ied-carrier-choice"><input type="radio" name="sequence-ied-carrier" data-ied-carrier="${i}" ${r.iedCarrier?'checked':''} ${locked?'disabled':''}>IED 网卡</label>`:'';
  const required=($('#mode').value==='站内远动校核'&&sameRole[0]===r)||(masterMode()&&r.role!=='监控后台'&&sameRole[0]===r)||($('#mode').value==='主站模拟预验收'&&sameRole[0]===r);
  const protocols=[deviceHas104(r)?'104':'',deviceHas61850(r)?'61850':''].filter(Boolean).map(p=>`<span class="protocol-pill">${p}</span>`).join('');
  const icon=r.role==='监控后台'?'<rect x="3" y="4" width="18" height="13" rx="2"/><path d="M8 20h8M12 17v3"/>':r.role==='主站对点模块'?'<rect x="4" y="4" width="16" height="16" rx="3"/><path d="M8 9h8M8 13h8M8 17h5"/>':'<rect x="4" y="3" width="16" height="18" rx="3"/><path d="M8 8h8M8 12h8M8 16h4"/>';
  return `<article class="receiver-card ${splitStationRemote(r)?'split-remote':''}"><div class="row device-card-header"><div class="device-identity"><span class="device-icon" aria-hidden="true"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round">${icon}</svg></span><div class="device-heading"><label class="receiver-enable">${required?'':`<input type="checkbox" data-receiver="${i}" data-key="enabled" ${enabled?'checked':''} ${state.server||state.connected?'disabled':''}>`}${escapeHtml(r.role)+roleNumber}</label><div class="device-protocols">${protocols}</div></div></div><span class="receiver-header-actions">${carrierChoice}${timeChoice}${currentChoice}${required?'':`<button class="delete" data-delete="${i}" aria-label="删除${escapeHtml(r.role)}" ${state.server||state.connected?'disabled':''}>×</button>`}</span></div>${masterMode()&&['主站对点模块','远动机'].includes(r.role)?renderMasterDeviceFields(r,i,cards,locked):splitStationRemote(r)?renderStationRemoteFields(r,i,cards,locked):(r.role==='监控后台'||($('#mode').value==='顺序转发'&&r.role==='远动机'))?render61850DeviceFields(r,i,cards,locked):`<div class="form-grid receiver-fields"><label class="device-address ${state.dual&&deviceHas61850(r)?'dual-address':''}">${state.dual?'A 网设备 IP':$('#mode').value==='主站模拟预验收'?'远动机 IP':'设备 IP'}<input data-receiver="${i}" data-key="ip" value="${escapeHtml(r.ip)}" placeholder="填写设备 IP" ${locked?'disabled':''}></label>${state.dual&&deviceHas61850(r)?`<label>B 网设备 IP<input data-receiver="${i}" data-key="ipB" value="${escapeHtml(r.ipB)}" placeholder="填写 B 网设备 IP" ${locked?'disabled':''}></label>`:''}${state.directLink?`<label>本机网卡<select data-receiver="${i}" data-key="directInterface" ${locked?'disabled':''}><option value="">请选择网卡</option>${cards.map(card=>`<option value="${escapeHtml(card)}" ${r.directInterface===card?'selected':''}>${escapeHtml(card)}</option>`).join('')}</select></label>${isIedAddressCarrier(r)?'':`<label>本机 IP<input data-receiver="${i}" data-key="localIp" value="${escapeHtml(r.localIp||'')}" placeholder="填写本机 IP" ${locked?'disabled':''}></label>`}<details class="receiver-advanced receiver-card-wide"><summary>子网掩码与网关</summary><div class="form-grid"><label>子网掩码<input data-receiver="${i}" data-key="localMask" value="${escapeHtml(r.localMask||'255.255.255.0')}" ${locked?'disabled':''}></label><label>默认网关（选填）<input data-receiver="${i}" data-key="gateway" value="${escapeHtml(r.gateway||'')}" placeholder="可留空" ${locked?'disabled':''}></label></div></details>`:''}</div>${deviceHas61850(r)?`<p class="master-network-hint" data-ied-peer="${i}" aria-live="polite"></p>`:''}`}</article>`;
 }).join('');
 renderTimeSettings();updateIedNetworkHints();
}
function timeSource(remote){
 const savedSide=remote ? (remote.sntpSide || 'other') : '';
 const side=savedSide==='downlinkB'&&!state.dual?'downlink':savedSide;
 if(side==='other') return {side,ip:remote.sntpIp||'',card:state.directLink?(remote.sntpCard||''):$('#switch-card').value};
 const up=side==='uplink', ip=side ? (up ? remote?.uplinkIp : side==='downlinkB'?remote?.ipB:remote?.ip) : '';
 const card=!side ? '' : state.directLink ? (up ? remote?.uplinkInterface : remote?.directInterface) : $(up || $('#mode').value==='主站模拟预验收' ? '#client-card' : '#server-card').value;
 return {side,ip:ip||'',card:card||''};
}
function renderTimeSettings(){
 const panel=$('#station-sntp-settings'), remote=directTimeRemote();
 panel.hidden=!remote||!$('#sntp-enabled').checked;
 if(panel.hidden){panel.innerHTML='';return}
 const source=timeSource(remote), locked=state.connected||state.server||remote.enabled===false, disabled=locked?'disabled':'';
 const cards=['以太网 1 · eth0','以太网 2 · eth1','以太网 3 · eth2','以太网 4 · eth3'];
 panel.innerHTML=`<div class="station-sntp-heading"><strong>SNTP 对时设置</strong><span>${escapeHtml(remoteDisplayName(remote))}</span></div><div class="station-sntp-fields"><label>对时来源<select data-time-key="sntpSide" ${disabled}><option value="other" ${source.side==='other'?'selected':''}>对时 IP</option>${splitStationRemote(remote)?`<option value="uplink" ${source.side==='uplink'?'selected':''}>104 上行</option><option value="downlink" ${source.side==='downlink'?'selected':''}>${state.dual?'61850 下行（A 网）':'61850 下行'}</option>${state.dual?`<option value="downlinkB" ${source.side==='downlinkB'?'selected':''}>61850 下行（B 网）</option>`:''}`:`<option value="downlink" ${source.side==='downlink'?'selected':''}>远动机 IP</option>`}</select></label><label>对时 IP<input data-time-key="sntpIp" value="${escapeHtml(source.ip)}" placeholder="${source.side==='other'?'填写对时 IP':'随所选来源自动填写'}" ${source.side==='other'?'':'readonly'} ${disabled}></label><label>本机网卡${source.side==='other'&&state.directLink?`<select data-time-key="sntpCard" ${disabled}><option value="">请选择网卡</option>${cards.map(card=>`<option value="${escapeHtml(card)}" ${source.card===card?'selected':''}>${escapeHtml(card)}</option>`).join('')}</select>`:`<input data-time-card value="${escapeHtml(source.card)}" placeholder="随所选来源自动填写" readonly ${disabled}>`}</label></div>`;
}
$('#station-sntp-settings').addEventListener('input',e=>{const remote=directTimeRemote(), key=e.target.dataset.timeKey;if(remote&&key)remote[key]=e.target.value});
$('#station-sntp-settings').addEventListener('change',e=>{if(e.target.dataset.timeKey==='sntpSide'){renderTimeSettings();updateConnection()}});
$('#receivers').addEventListener('input',e=>{if(e.target.dataset.sharedField){$('#'+e.target.dataset.sharedField).value=e.target.value;updateIedNetworkHints();return}if(e.target.dataset.receiver!==undefined){const current=enabled104Remotes()[state.active], key=e.target.dataset.key;state.receivers[+e.target.dataset.receiver][key]=e.target.type==='checkbox'?e.target.checked:e.target.value;syncDeviceLinks(current);updateIedNetworkHints()}});
$('#receivers').addEventListener('change',e=>{
 if(e.target.dataset.iedCarrier!==undefined){const index=+e.target.dataset.iedCarrier;state.receivers.forEach((r,i)=>{r.iedCarrier=i===index});renderReceivers();updateConnection();$(`[data-ied-carrier="${index}"]`)?.focus();return}
 if(e.target.dataset.sharedField){$('#'+e.target.dataset.sharedField).value=e.target.value;return}
 if(e.target.hasAttribute('data-remote-time')){$('#sntp-enabled').checked=e.target.checked;renderReceivers();updateConnection();return}
 if(['enabled'].includes(e.target.dataset.key)){syncDeviceLinks();if(!directTimeRemote())$('#sntp-enabled').checked=false;renderReceivers()}
});
$('#receivers').addEventListener('click',e=>{
 const dualButton=e.target.closest('[data-master-dual]');if(dualButton){setDual(dualButton.dataset.masterDual==='true');return}
 const advancedButton=e.target.closest('[data-advanced-trigger]');
 if(advancedButton){
  const group=advancedButton.closest('.device-advanced'), wasOpen=advancedButton.getAttribute('aria-expanded')==='true';
  group.querySelectorAll('[data-advanced-trigger]').forEach(button=>{const open=!wasOpen&&button===advancedButton;button.setAttribute('aria-expanded',String(open));document.getElementById(button.getAttribute('aria-controls')).hidden=!open});
  return;
 }
 const selected=e.target.closest('[data-set-current]');
 if(selected&&!selected.disabled){const remote=state.receivers[+selected.dataset.setCurrent], index=enabled104Remotes().indexOf(remote);if(index>=0){state.active=index;renderChannels();renderReceivers();updateConnection()}return}
 const b=e.target.closest('[data-delete]');if(b){const current=enabled104Remotes()[state.active];state.receivers.splice(+b.dataset.delete,1);syncDeviceLinks(current);if(!directTimeRemote())$('#sntp-enabled').checked=false;renderReceivers();updateConnection()}
});
function addDevice(role){if(masterMode())return;if(role==='远动机'&&$('#mode').value!=='顺序转发'&&state.receivers.filter(r=>r.role===role).length>=4)return;state.receivers.push({role,ip:'',ipB:'',enabled:true,directInterface:'',localIp:'',localMask:'255.255.255.0',gateway:''});initializeDirectReceivers();syncDeviceLinks();renderReceivers();updateConnection();$$('#receivers .receiver-card input[data-key="ip"]').at(-1)?.focus()}
$('#add-receiver').onclick=()=>addDevice('远动机');
$('#add-backend').onclick=()=>addDevice('监控后台');
function syncSwitchInterface(){
 if(state.directLink)return;
 for(const id of ['client-card','server-card','server-card-b'])$('#'+id).value=$('#switch-card').value;
}
$('#switch-card').addEventListener('change',()=>{syncSwitchInterface();renderTimeSettings();updateConnection()});
function renderAccessMode(){
 syncSwitchInterface();
 const stationSwitch=$('#mode').value==='站内远动校核'&&!state.directLink;
 $('#server-card').parentElement.firstChild.textContent=usesDeviceLinks()&&!state.dual?'本机网卡':'服务网卡 A';
 $('#service-ip').parentElement.firstChild.textContent=usesDeviceLinks()&&!state.dual?'本机 IP':'服务 IP A';
 $('.server-network').classList.toggle('direct-access',state.directLink);
 $('#server-network-mode').hidden=state.directLink;
 $('#server-network-fields').hidden=true;
 $('#server-network-hint').hidden=state.directLink;
 $('#server-mask-field').hidden=state.directLink;
 $('#service-ip').parentElement.hidden=usesDeviceLinks();
 $('#service-ip-b').parentElement.hidden=usesDeviceLinks()||!state.dual;
 $('#client-card').parentElement.hidden=!state.directLink;
 $('#switch-network').hidden=state.directLink;
 $('#switch-dual-hint').hidden=!state.dual;
 $('#switch-dual-hint').textContent=stationSwitch?'61850 A、B 网地址共用一条物理链路，不具备链路冗余；隔离网络需先确认可达。':'A、B 网地址共用一条物理链路，不具备链路冗余。';
 $('#single').textContent='单网';
 $('#dual').textContent='双网';
 $('#station-ied-source').hidden=true;
 $('#client-ip').parentElement.firstChild.textContent='本机 IP';
 $('#client-gateway').parentElement.firstChild.textContent=stationSwitch?'本机默认网关（选填）':'默认网关（选填）';
 $('.client-network-advanced summary').firstChild.textContent=stationSwitch?'子网掩码与默认网关':'子网掩码与网关';
 $('#station-downlink-shared .shared-advanced summary').firstChild.textContent=stationSwitch?'IED 地址掩码':'子网掩码与网关';
 $('#station-shared-gateway').parentElement.hidden=stationSwitch;
 $('#server-mask-field').firstChild.textContent=state.dual?'A 网子网掩码':'子网掩码';
 $('#station-gateway-label').textContent=state.dual?'A 网网关（选填）':'网关（选填）';
 $$('[data-station-dual-network]').forEach(el=>el.hidden=!state.dual);
 $('[data-station-shared-b="master-gateway-b"]').parentElement.hidden=stationSwitch||!state.dual;
 $$('[data-station-shared-b]').forEach(el=>{el.value=$('#'+el.dataset.stationSharedB).value});
 $('.time-panel').hidden=(state.directLink&&!usesDeviceLinks())||$('#mode').value==='主站模拟预验收';
 $('#access-options').hidden=false;
 $('#access-direct').disabled=state.dual;
 $('#access-direct').title=state.dual?'双网仅支持交换机接入，请先切换单网':'';
 $('#access-direct-hint').hidden=!state.directLink;
 $('#receiver-hint').hidden=state.directLink;
 $('#access-switch').classList.toggle('selected',!state.directLink);
 $('#access-direct').classList.toggle('selected',state.directLink);
 $('#access-switch').setAttribute('aria-pressed',String(!state.directLink));
 $('#access-direct').setAttribute('aria-pressed',String(state.directLink));
}
function setDual(dual){if(dual&&state.directLink)return;state.dual=dual;$('#single').classList.toggle('selected',!dual);$('#dual').classList.toggle('selected',dual);$('#single').setAttribute('aria-pressed',String(!dual));$('#dual').setAttribute('aria-pressed',String(dual));$('#card-b-field').hidden=!dual;$$('.dual-field').forEach(el=>el.hidden=!dual);renderAccessMode();renderReceivers();renderIeds();updateConnection()}
function setDirectLink(direct){
 if(state.server||state.dual||state.directLink===direct)return;
 if(direct&&!state.directLinkVisited) state.directLinkVisited=true;
 state.directLink=direct; if(direct) initializeDirectReceivers();
 if(usesDeviceLinks()) syncDeviceLinks();
 renderAccessMode();renderReceivers();updateConnection();
}
$('#single').onclick=()=>setDual(false);$('#dual').onclick=()=>setDual(true);
$('#access-switch').onclick=()=>setDirectLink(false);$('#access-direct').onclick=()=>setDirectLink(true);
$('#refresh-cards').onclick=()=>toast('已刷新演示网卡列表');
function renderIeds(){
 $('#ied-count').textContent=`${state.ieds.filter(ied=>ied.selected).length} 台`;
}
$('#sntp-enabled').onchange=updateConnection;
$('#start-server').onclick=()=>{if(state.running)return toast('请先暂停模拟对点');if(!state.server){if(!state.ieds.some(x=>x.selected)){ $('#ied-summary').focus();return toast('当前工程没有可模拟的 IED，请检查 SCD 导入。')}if(!validIp($('#service-ip').value)||!validMask($('#mask').value)){$('#service-ip').focus();return toast('请检查服务地址与掩码')}if(!state.receivers.length||state.receivers.some(r=>!validIp(r.ip)||(state.dual&&!validIp(r.ipB))))return toast('请为每个接收方填写有效的源 IP 地址');if(new Set(state.receivers.map(r=>r.ip)).size!==state.receivers.length)return toast('接收方源 IP 不能重复');if(state.dual&&!validMask($('#master-mask-b').value))return toast('请检查 B 网子网掩码');if($('#sntp-enabled').checked&&!validIp($('#sntp-ip').value))return toast('请填写有效的 SNTP 对时 IP')}state.server=!state.server;$$('.server-columns input,.server-columns select,.server-columns button').forEach(x=>x.disabled=state.server);renderReceivers();renderIeds();updateConnection();log(state.server?'61850 服务已模拟启动':'61850 服务已停止','log.comm');saveDraft()};
['server-card','service-ip','mask','station-shared-gateway'].forEach(id=>$('#'+id).addEventListener('input',syncDeviceLinks));
['mask','master-mask-b'].forEach(id=>$('#'+id).addEventListener('input',updateIedNetworkHints));
$('#station-downlink-shared').addEventListener('input',e=>{if(e.target.dataset.stationSharedB){$('#'+e.target.dataset.stationSharedB).value=e.target.value;updateIedNetworkHints()}else if(e.target.id==='mask')updateIedNetworkHints()});
const savedFields=['switch-card','station-shared-gateway','master-mask-b','master-gateway-b','client-card','client-ip','client-mask','client-gateway','port104','asdu104','timeout104','cot104','receiveIoaOffset','server-card','server-card-b','service-ip','service-ip-b','mask','sntp-ip','sntp-card'];
// Persist only the IED names and selections from the current demonstration fixture.
function saveDraft(showToast=true){try{localStorage.setItem('pmg-prototype-v1',JSON.stringify({channels:state.channels,active:state.active,receivers:state.receivers,dual:state.dual,directLink:state.directLink,directLinkVisited:state.directLinkVisited,iedSelection:state.ieds.filter(ied=>ied.selected).map(ied=>ied.name),sntp:$('#sntp-enabled').checked,fields:Object.fromEntries(savedFields.map(id=>[id,$('#'+id).value]))}));if(showToast)toast('演示配置已保存在此浏览器')}catch{toast('浏览器不允许本地保存，配置仅在本次页面内保留')}}
function loadDraft(){try{const d=JSON.parse(localStorage.getItem('pmg-prototype-v1'));if(!d)return;if(Array.isArray(d.channels)&&d.channels.length===4&&d.channels.every(x=>typeof x.ip==='string'&&typeof x.enabled==='boolean'))state.channels=d.channels;if(Number.isInteger(d.active)&&d.active>=0&&d.active<4)state.active=d.active;if(Array.isArray(d.receivers)&&d.receivers.every(x=>['远动机','监控后台','主站对点模块'].includes(x.role)&&typeof x.ip==='string'&&typeof x.ipB==='string'))state.receivers=d.receivers;if(Array.isArray(d.iedSelection)&&d.iedSelection.every(name=>typeof name==='string'))state.ieds.forEach(ied=>{ied.selected=d.iedSelection.includes(ied.name)});state.dual=!!d.dual;state.directLink=!state.dual&&!!d.directLink;state.directLinkVisited=!!d.directLinkVisited;$('#sntp-enabled').checked=!!d.sntp;for(const id of savedFields)if(typeof d.fields?.[id]==='string')$('#'+id).value=d.fields[id];if(typeof d.fields?.['switch-card']!=='string'&&d.fields?.['client-card'])$('#switch-card').value=d.fields['client-card']}catch{/* 损坏或被禁用的浏览器存储使用示例默认值。 */}}
function importIcon(name){return `<span class="import-icon icon-${name}" aria-hidden="true"></span>`}
function renderImports(){
 $('#imports').innerHTML=fileData.map((f,i)=>`<div class="import-row file-${i}">
 <div class="file-info"><span class="file-icon">${i===2?importIcon('location'):`<img src="assets/generated/import/document.svg" alt=""><span class="file-extension">${f.name}</span>`}</span><div class="file-copy"><div class="file-title"><h2>${i===2?f.name:f.name.toLowerCase()}</h2><button class="file-help" data-info-file="${i}" aria-label="${f.name} 文件说明">${importIcon('info')}</button></div><p>${f.desc}</p><p class="file-name" title="${escapeHtml(f.file)}">${f.loaded?escapeHtml(f.file):''}</p></div></div>
 <div class="counts-frame">${f.loaded?`<div class="counts">${['遥信','遥测','遥控','遥调'].map((type,j)=>`<div class="count-cell count-${j}"><span class="count-dot"></span><span>${type}<strong>${f.counts[j]}</strong></span></div>`).join('')}</div>`:`<div class="counts-empty"><span class="empty-chart">${importIcon('chartcolumn')}</span><div><p>导入后显示点位数量</p><p>遥信 / 遥测 / 遥控 / 遥调</p></div></div>`}</div>
 <div class="import-state"><span class="badge ${f.loaded?'':'warn'}">${f.loaded?'已导入':'待导入'}</span>${f.loaded?`<p>${f.importedAt||'2026-09-29 09:30:00'}</p><p>导入成功</p>`:'<p>尚未选择文件</p>'}</div>
 <div class="file-actions"><button class="view-file" data-view-file="${i}" ${!f.loaded?'disabled':''}>${importIcon('eye')}查看</button><button class="${f.loaded?'reimport-file':'new-import'}" data-import-file="${i}">${importIcon('upload')}${f.loaded?'重新导入':'导入'}</button></div></div>`).join('');
}

$('#imports').onclick=e=>{const b=e.target.closest('button');if(!b)return;if(b.dataset.infoFile!==undefined){const descriptions=['变电站配置描述文件，包含 IED、通信配置和站内模型。支持 .scd 文件。','远动配置文件，包含转发点及合成信号关系。支持 .rcd 文件。','调度主站点表，请按模板维护列。支持 .xlsx 和 .xls。','全站测控点信息文件，用于设备模型与后台点表映射。'];modal(fileData[+b.dataset.infoFile].name+' 文件说明','<p>'+descriptions[+b.dataset.infoFile]+'</p>');return}if(b.dataset.viewFile!==undefined){const f=fileData[+b.dataset.viewFile];modal(f.name+' · 点表预览',`<p class="muted">${escapeHtml(f.file)} · 演示样例</p><table><thead><tr><th>点号</th><th>点名</th><th>类型</th></tr></thead><tbody>${pointNames.slice(0,8).map((name,i)=>`<tr><td>${i+1}</td><td>${name}</td><td>遥信</td></tr>`).join('')}</tbody></table>`)}else{selectedFile=+b.dataset.importFile;$('#file-picker').value='';$('#file-picker').click()}};
$('#file-picker').onchange=e=>{const file=e.target.files[0];if(!file)return;fileData[selectedFile].file=file.name;fileData[selectedFile].loaded=true;fileData[selectedFile].importedAt=new Date().toLocaleString('sv-SE');renderImports();state.validated=false;renderValidation();log('已选择 '+file.name,'log.import');toast('原型仅展示文件名，不解析或上传文件')};
const checks=[['SCD 文件结构','SCD','结构完整，IED 名称与通信地址有效'],['RCD 点号唯一性','RCD','未发现重复点号'],['主站点表完整性','主站点表','必填字段完整'],['RCD → SCD 映射','RCD / SCD','12 个演示点中 1 个缺少匹配项'],['主站 → RCD 一致性','主站点表 / RCD','演示点号与类型一致']];
function stats(items){return items.map(([name,value])=>`<div class="stat">${name}<strong>${value}</strong></div>`).join('')}
const validation={tab:'校验总览',time:''};
function renderValidation(){
 $('#validation-files').innerHTML=fileData.map(f=>`<div class="validation-file"><div class="row"><strong>${f.name}</strong><span class="${f.loaded?'good':'muted'}">${f.loaded?'✓ 已导入':'可选 · 未导入'}</span></div><p title="${escapeHtml(f.file)}">${escapeHtml(f.file)}</p><span class="muted">${f.loaded?'纳入本轮文件范围':'本轮不参与校验'}</span></div>`).join('');
 $('#validation-stats').innerHTML=stats([['校验项目',checks.length],['通过',state.validated?4:'—'],['需处理',state.validated?1:'—'],['待校验',state.validated?0:checks.length]]);
 $('#validation-status').textContent=state.validated?'校验完成 · 1 项映射问题需处理':'尚未执行校验';
 $('#validation-guidance').textContent=state.validated?'文件检查通过；发现一个 RCD 点缺少 SCD 匹配项，请核对关联后重新校验。':'本轮包含文件结构、点号唯一性、必填字段和跨文件关联检查。';
 $('#validation-conclusion').classList.toggle('has-issues',state.validated);
 $('#validation-issues').hidden=!state.validated;
 $('#validation-time').textContent=state.validated?'最近校验：'+validation.time:'未校验';
 $('#validate').textContent=state.validated?'重新校验':'开始校验';
 $('#validation-title').textContent=validation.tab;
 const q=$('#validation-search').value.trim().toLowerCase();
 const rows=checks.map((c,i)=>({c,i})).filter(({c,i})=>(validation.tab==='校验总览'||(validation.tab==='文件校验'?i<3:i>=3))&&(!$('#validation-only-issues').checked||(state.validated&&i===3))&&c.join(' ').toLowerCase().includes(q));
 $('#validation-rows').innerHTML=rows.map(({c,i})=>`<tr class="${state.validated&&i===3?'validation-issue-row':''}"><td><strong>${c[0]}</strong></td><td>${c[1]}</td><td><span class="result-tag ${state.validated?(i===3?'fail':'pass'):'pending'}">${state.validated?(i===3?'! 需处理':'✓ 通过'):'待校验'}</span></td><td>${state.validated?c[2]:'尚未执行此项检查'}</td><td><button data-check-detail="${i}" ${!state.validated?'disabled':''}>${i===3?'查看问题':'查看详情'}</button></td></tr>`).join('')||'<tr><td colspan="5" class="validation-no-match">当前筛选下没有校验项目</td></tr>';
 $('#validation-visible').textContent=`显示 ${rows.length} / ${checks.length} 项`;
 $$('#validation-tabs button').forEach(b=>{b.classList.toggle('selected',b.dataset.validation===validation.tab);b.setAttribute('aria-pressed',String(b.dataset.validation===validation.tab))});
 if(typeof renderCoherence==='function')renderCoherence();
 if(typeof renderFileValidation==='function')renderFileValidation();
}
$('#validate').onclick=()=>{state.validated=true;validation.time=new Date().toLocaleString('sv-SE');renderValidation();log('静态校验完成：4 项通过，1 项需关注','log.validate');toast('演示校验完成')};
$('#validation-tabs').onclick=e=>{const b=e.target.closest('[data-validation]');if(b){validation.tab=b.dataset.validation;renderValidation()}};
$('#validation-only-issues').onchange=renderValidation;$('#validation-search').oninput=renderValidation;
$('#validation-issues').onclick=()=>{validation.tab='一致性校验';$('#validation-only-issues').checked=true;$('#validation-search').value='';renderValidation();$('.validation-detail').scrollIntoView({block:'start'})};
$('#validation-rows').onclick=e=>{const b=e.target.closest('[data-check-detail]');if(!b)return;const i=+b.dataset.checkDetail,c=checks[i];modal(c[0],i===3?`<div class="validation-problem"><span class="result-tag fail">映射缺失 · 演示问题</span><h3>5011 保护装置告警</h3><p>RCD 点号：111</p><p>RCD Reference：RTU/LD0/GGIO1.Ind11.stVal</p><p>SCD 匹配项：未找到</p></div><h3>处理建议</h3><p>核对 SCD 与 RCD 的工程版本、IED 名称和数据引用，修正源文件或关联关系后重新导入并校验。</p><p class="muted">此原型展示固定样例，不会解析文件或修改实际映射。</p>`:`<div class="mapping-detail"><p><span>数据来源</span><strong>${c[1]}</strong></p><p><span>结果</span><strong class="good">通过</strong></p><p><span>检查说明</span><strong>${c[2]}</strong></p></div><p class="muted">当前结果为演示样例。</p>`)};
const simulationTabs=['主站模拟','61850装置模拟','站内远动校核','顺序转发','主厂站自动对点','后台验证'];
const report={filter:'all',task:null};
const sim={selected:new Set(pointNames.map((_,i)=>i)),filters:{},onlyExceptions:false,queue:[],batchSize:0,paused:false,manual:false};
function isSequence(){return state.tab==='顺序转发'}
function pointSearchPlaceholder(){return state.tab==='主站模拟'||state.tab==='后台验证'?'搜索点名':state.tab==='61850装置模拟'?'搜索 IED、名称或 Reference':'搜索点名或 Reference'}
function updateSubtitle(){
 $('#simulation-subtitle').textContent=`当前通道：${state.active<0?'未选择':'远动机 '+(state.active+1)}`;
 renderReviewProtocol('sim-104-status','104',state.connected);
 renderReviewProtocol('sim-61850-status','61850',state.server);
 refreshReviewFooter();
}
function renderSimulationTabs(){
 const mode=$('#mode').value==='主站模拟预验收'?'主站模拟':$('#mode').value;
 const visible=$('#show-debug').checked?simulationTabs:[mode,...(mode==='站内远动校核'?['后台验证']:[])];
 if(!visible.includes(state.tab))state.tab=mode;
 $('#simulation-tabs').innerHTML=visible.map(name=>`<button data-sim="${name}" aria-pressed="${state.tab===name}" class="${state.tab===name?'selected':''}">${name}</button>`).join('');
 $('#scope-field').hidden=isSequence();$('#forward-mode-field').hidden=!isSequence();
 $('#test-value-field').hidden=isSequence();
 $('#point-search').placeholder=pointSearchPlaceholder();
 const telemetryOnly=isSequence()||state.tab==='站内远动校核';
 $$('#point-type option').forEach(o=>o.disabled=telemetryOnly&&['遥控','遥调'].includes(o.value));
 if(telemetryOnly&&['遥控','遥调'].includes($('#point-type').value))$('#point-type').value='遥信';
 const commands=state.tab==='主站模拟'?['总召','时钟同步','测试帧','链路复位']:state.tab==='61850装置模拟'?['全部遥信复位','全部恢复默认','全部发送']:[];
 $('#debug-actions').hidden=!commands.length;
 $('#debug-actions').innerHTML='<span class="muted">协议操作</span>'+commands.map(c=>`<button data-debug="${c}">${c}</button>`).join('');
 updateSubtitle();renderPointHeader();syncRunButtons();
 $('#point-interaction-hint').textContent=isSequence()?'手动批次开始后，双击主站点名发送；其他单元格查看详情':'双击点名查看映射详情';
}
function changeWorkspace(name){stopRun();state.results=[];report.task=null;sim.filters={};sim.onlyExceptions=false;state.tab=name;renderSimulationTabs();renderPoints();renderReport();$('#run-progress').textContent='就绪 · 等待开始';}
$('#simulation-tabs').onclick=e=>{const b=e.target.closest('[data-sim]');if(!b)return;if(state.running||sim.paused)return toast('请先停止当前任务');changeWorkspace(b.dataset.sim)};
$('#show-debug').onchange=()=>{if(state.running||sim.paused){$('#show-debug').checked=!$('#show-debug').checked;return toast('请先停止当前任务')}changeWorkspace(state.tab)};
let previousMode=$('#mode').value;
$('#mode').onchange=e=>{if(state.running||sim.paused){e.target.value=previousMode;return toast('请先停止当前任务')}previousMode=e.target.value;changeWorkspace(e.target.value==='主站模拟预验收'?'主站模拟':e.target.value)};
function pointName(i,type=$('#point-type').value){return type==='遥测'?['母线 A 相电压','母线 B 相电压','母线 C 相电压','线路 A 相电流','线路 B 相电流','线路 C 相电流','有功功率','无功功率','功率因数','系统频率','直流母线电压','主变油温'][i]:pointNames[i]}
function pointResult(i){return state.results.find(r=>r.ioa===i+1&&(state.tab!=='主站模拟'||r.type===$('#point-type').value))}
function pointColumns(){
 if(isSequence())return ['主站点号','主站点名','RCD点号','RCD点名','下次发送值','RCD Reference','子信号','61850 Reference','IED','映射状态','本地模型状态','发送值','不可执行原因','完成时间'];
 if(state.tab==='站内远动校核')return ['RCD点号','RCD点名称','测试值','实际值','状态','误差(%)','失败原因','RCD Reference','61850 Reference'];
 if(state.tab==='主站模拟')return ['IOA','点名','类型','接收值','品质','源端时标','状态'];
 if(state.tab==='61850装置模拟')return ['IED','名称','Reference','FC','类型','模型值','状态'];
 if(state.tab==='后台验证')return ['主站点表名称','104 IOA','模拟主站值','源端时标','后台记录','结果'];
 return ['主站点号','主站点名','RCD点号','61850 Reference','接收值','转发状态','完成时间'];
}
function pointCells(i){
 const r=pointResult(i),type=$('#point-type').value,rcd=`RTU/LD0/GGIO1.Ind${i+1}.stVal`,ref=`C_B5011X/LD0/GGIO1.Ind${i+1}.stVal`,value=r?.value??$('#test-value').value;
 if(isSequence())return [i+1,pointName(i),i+101,pointName(i),'分 → 合',rcd,i<3?'智能终端事故总信号':'—',ref,'C_B5011X',i<3?'合成信号 → 子信号':'RCD → SCD 已关联',r?(r.status==='通过'?'已更新':'更新异常'):'可执行',r?value:'—',r?.status==='异常'?'模型更新失败':'—',r?.time||'—'];
 if(state.tab==='站内远动校核')return [i+101,pointName(i),value,r?(r.status==='通过'?value:'—'):'—',r?.status||'未测',r?(r.status==='通过'?'0.00':'—'):'—',r?.status==='异常'?'等待接收超时':'—',rcd,ref];
 if(state.tab==='主站模拟')return [i+1,pointName(i),type,r?value:'—',r?(r.quality||'有效'):'—',r?.time||'—',r?.status||'待接收'];
 if(state.tab==='61850装置模拟')return ['C_B5011X',pointName(i),ref,type==='遥测'?'MX':'ST',type,r?value:'0',r?.status||'待更新'];
 if(state.tab==='后台验证')return [pointName(i),i+1,r?value:'—',r?.time||'—',r?.status==='通过'?'匹配到演示记录':'—',r?.status||'待比对'];
 return [i+1,pointName(i),i+101,ref,r?value:'—',r?.status||'待转发',r?.time||'—'];
}
function columnWidth(name){
 if(name.includes('Reference'))return 220;
 if(name.includes('名称')||name.includes('点名'))return 185;
 if(name.includes('原因'))return 165;
 if(name.includes('状态')||name.includes('时间')||name.includes('时标'))return 120;
 return 90;
}
function renderPointHeader(){
 $('.simulation-table table').style.minWidth=(40+pointColumns().reduce((sum,c)=>sum+columnWidth(c),0))+'px';
 $('#point-head').innerHTML=`<tr><th class="select-column"><input id="select-all-points" type="checkbox" aria-label="全选点位" ${sim.selected.size===pointNames.length?'checked':''}></th>${pointColumns().map(c=>`<th style="width:${columnWidth(c)}px">${c}</th>`).join('')}</tr><tr class="column-filters"><th></th>${pointColumns().map((c,i)=>`<th><input data-column="${i}" aria-label="筛选${c}" placeholder="过滤" value="${escapeHtml(sim.filters[i]||'')}"></th>`).join('')}</tr>`;
}
function pointsInScope(){return pointNames.map((_,i)=>i).filter(i=>{
 const r=pointResult(i),scope=$('#point-scope').value;
 return isSequence()||state.tab==='主站模拟'||!((scope==='仅未测'&&r)||(scope==='仅失败'&&r?.status!=='异常')||['仅人工关联','仅未关联'].includes(scope));
})}
function filteredPoints(){return pointsInScope().filter(i=>{
 const cells=pointCells(i),r=pointResult(i),search=$('#point-search').value.trim().toLowerCase();
 const searchable=pointColumns().map((name,index)=>/点名|名称|Reference|子信号|^IED$/.test(name)?cells[index]:'').join(' ');
 return searchable.toLowerCase().includes(search)&&(!sim.onlyExceptions||r?.status==='异常')&&Object.entries(sim.filters).every(([col,q])=>String(cells[col]).toLowerCase().includes(q.toLowerCase()));
})}
function setSimulationCounts(markup){
 $('#simulation-counts').innerHTML=markup;
 $('#point-only-exceptions').checked=sim.onlyExceptions;
 refreshReviewFooter();
}
function renderPoints(){
 const rows=filteredPoints();
 $('#point-rows').innerHTML=rows.map(i=>`<tr data-point="${i}" class="${pointResult(i)?.status==='异常'?'failed-row':''}"><td class="select-column"><input type="checkbox" data-select-point="${i}" aria-label="选择点位 ${i+1}" ${sim.selected.has(i)?'checked':''} ${state.running||sim.paused?'disabled':''}></td>${pointCells(i).map((v,col)=>`<td data-cell="${col}" title="${escapeHtml(v)}" class="${['通过','已更新','可执行','RCD → SCD 已关联'].includes(v)?'good':['异常','更新异常'].includes(v)?'bad':''}">${escapeHtml(v)}</td>`).join('')}</tr>`).join('')||`<tr><td colspan="${pointColumns().length+1}" class="muted empty-points">没有符合条件的点位</td></tr>`;
 const passed=state.results.filter(r=>r.status==='通过').length,failed=state.results.length-passed;
 setSimulationCounts(`<span>${$('#point-type').value}${state.tab==='主站模拟'?'总点数':'总数'} <b>${pointNames.length}</b></span><span>已选 <b>${sim.selected.size}</b></span><span>可执行 <b>${pointNames.length}</b></span><span class="good">成功 <b>${passed}</b></span>`);
 $('#point-total').textContent=`显示 ${rows.length} / ${pointNames.length} 个点位 · 演示数据`;
 const all=$('#select-all-points');all.checked=sim.selected.size===pointNames.length;all.indeterminate=sim.selected.size>0&&sim.selected.size<pointNames.length;all.disabled=state.running||sim.paused;
 document.dispatchEvent(new Event('prototype-points-render'));
}
$('#point-head').oninput=e=>{if(e.target.dataset.column!==undefined){sim.filters[e.target.dataset.column]=e.target.value;renderPoints()}};
$('#point-head').onchange=e=>{if(e.target.id==='select-all-points'){sim.selected=e.target.checked?new Set(pointNames.map((_,i)=>i)):new Set();renderPoints()}};
$('#point-rows').onchange=e=>{if(e.target.dataset.selectPoint!==undefined){const i=+e.target.dataset.selectPoint;e.target.checked?sim.selected.add(i):sim.selected.delete(i);renderPoints()}};
$('#point-only-exceptions').onchange=e=>{sim.onlyExceptions=e.target.checked;renderPoints()};
$('#point-search').oninput=renderPoints;$('#point-scope').onchange=renderPoints;
$('#point-type').onchange=()=>{state.results=[];report.task=null;sim.filters={};sim.onlyExceptions=false;renderPointHeader();renderPoints();renderReport();$('#run-progress').textContent='就绪 · 等待开始'};
$('#test-value').oninput=renderPoints;
$('#forward-mode').onchange=syncRunButtons;
function syncRunButtons(){
 $('#run').textContent=sim.paused?'▷ 继续':isSequence()?($('#forward-mode').value==='manual'?'▷ 开始手动转发':'▷ 开始转发'):state.tab==='后台验证'?'▷ 开始演示比对':'▷ 开始对点';
 $('#run').disabled=state.running;$('#pause-run').disabled=!state.running;$('#stop-run').disabled=!state.running&&!sim.paused;$('#reset-run').disabled=state.running||sim.paused;
 $$('.simulation-fields input,.simulation-fields select').forEach(el=>el.disabled=state.running||sim.paused);
 document.dispatchEvent(new Event('prototype-task-change'));
}
function stopRun(){clearInterval(timer);timer=null;state.running=false;sim.paused=false;sim.manual=false;syncRunButtons()}
function recordPoint(i){
 const r={ioa:i+1,name:pointName(i),type:$('#point-type').value,value:$('#test-value').value,status:i===10?'异常':'通过',time:new Date().toLocaleTimeString('zh-CN'),actual:i===10?'—':$('#test-value').value,reason:i===10?(isSequence()?'模型更新失败':'等待接收超时'):'—'};
 const previous=state.results.findIndex(x=>x.ioa===r.ioa);if(previous>=0)state.results[previous]=r;else state.results.push(r);
 $('#run-progress').textContent=`${isSequence()?'转发':'执行'}中 · 已完成 ${state.results.length} / ${sim.batchSize}`;
 renderPoints();renderReport();
}
function finishRun(){if(report.task)report.task.status='已完成';stopRun();renderReport();renderPoints();const failed=state.results.filter(r=>r.status==='异常').length;$('#run-progress').textContent=`已完成 · ${state.results.length-failed} 项成功，${failed} 项异常`;log($('#run-progress').textContent);toast('演示完成，可查看执行报告')}
function startTimer(){timer=setInterval(()=>{recordPoint(sim.queue.shift());if(!sim.queue.length)finishRun()},+$('#run-interval').value)}
$('#run').onclick=()=>{
 const needs104=state.tab!=='61850装置模拟'&&!isSequence();const needs61850=state.tab!=='主站模拟'&&state.tab!=='后台验证';
 if((needs104&&!state.connected)||(needs61850&&!state.server)){toast('请先在通道建立页启动所需的模拟通信服务');navigate('network');return}
 if(!$('#run-interval').checkValidity()||!$('#test-value').checkValidity())return toast('请检查间隔与测试值');
 if(!sim.paused){sim.queue=pointsInScope().filter(i=>sim.selected.has(i));if(!sim.queue.length)return toast('请选择至少一个符合执行范围的点位');state.results=[];report.task={mode:state.tab,channel:state.active+1,started:new Date().toLocaleString('sv-SE'),total:sim.queue.length,status:'执行中'};sim.batchSize=sim.queue.length;sim.manual=isSequence()&&$('#forward-mode').value==='manual'}
 state.running=true;sim.paused=false;if(report.task)report.task.status='执行中';renderReport();syncRunButtons();renderPoints();
 $('#run-progress').textContent=sim.manual?'手动批次已开始 · 双击主站点名发送':'正在执行演示任务…';log('开始 '+state.tab+' 演示');
 if(!sim.manual)startTimer();
};
$('#pause-run').onclick=()=>{clearInterval(timer);timer=null;state.running=false;sim.paused=true;if(report.task)report.task.status='已暂停';renderReport();syncRunButtons();$('#run-progress').textContent='已暂停 · 可继续或停止';log('演示任务已暂停')};
$('#stop-run').onclick=()=>{if(report.task)report.task.status='已停止';stopRun();renderReport();renderPoints();$('#run-progress').textContent='已停止 · 保留本次执行结果';log('演示任务已停止')};
$('#reset-run').onclick=()=>{if(state.running||sim.paused)return;stopRun();state.results=[];report.task=null;sim.onlyExceptions=false;renderPoints();renderReport();$('#run-progress').textContent='就绪 · 结果已清空'};
$('#point-rows').ondblclick=e=>{
 if(e.target.matches('input'))return;const row=e.target.closest('[data-point]');if(!row)return;const i=+row.dataset.point;
 if(sim.manual&&state.running&&e.target.dataset.cell==='1'){
  if(!sim.selected.has(i))return toast('此点未加入当前批次');recordPoint(i);sim.queue=sim.queue.filter(x=>x!==i);if(!sim.queue.length)finishRun();return;
 }
 modal('点位映射详情',`<div class="mapping-detail">${pointColumns().map((c,j)=>`<p><span>${c}</span><strong>${escapeHtml(pointCells(i)[j])}</strong></p>`).join('')}</div>`);
};
$('#sim-stop-service').onclick=()=>{if(state.running||sim.paused)return toast('请先停止当前任务');if(state.connected)$('#connect104').click();if(state.server)$('#start-server').click();updateSubtitle()};
$('#debug-actions').onclick=e=>{const b=e.target.closest('[data-debug]');if(!b)return;const ready=state.tab==='主站模拟'?state.connected:state.server;if(!ready)return toast('请先启动对应的模拟通信服务');log('模拟协议操作：'+b.dataset.debug);toast(b.dataset.debug+' · 已模拟执行')};
function reportRows(){return report.task?.recordingOnly?report.task.points:state.results}
function visibleReportRows(){
 const q=$('#report-search').value.trim().toLowerCase(),type=$('#report-type').value;
 return reportRows().filter(r=>(report.filter==='all'||r.status===report.filter)&&(type==='all'||r.type===type)&&(r.name+' '+r.ioa).toLowerCase().includes(q));
}
function renderReport(){
 const task=report.task,recording=!!task?.recordingOnly,results=reportRows(),count=results.length,passed=results.filter(r=>r.status==='通过').length,failed=recording?results.filter(r=>r.status==='异常').length:count-passed,total=task?.total||0;
 $('#report-task-title').textContent=task?task.mode+(recording?' · 本次接收记录':' · 本轮执行报告'):'尚未开始任务';
 $('#report-task-status').textContent=task?.status||'待执行';
 $('#report-task-status').classList.toggle('warn',!!task&&task.status!=='已完成');
 const targetLabel=task?.mode==='顺序转发'?'IEC 61850 模拟服务':task?.mode==='主厂站自动对点'?'主站对点模块':task?'远动机 '+task.channel:'—';
 $('#report-meta').innerHTML=`<span>开始时间 <b>${task?.started||'—'}</b></span><span>当前通道 <b>${targetLabel}</b></span><span>计划点数 <b>${total||'—'}</b></span>`;
 $('#report-progress-text').textContent=total?(recording?`已收到 ${count} / ${total} 点 · ${task.samples.length} 条接收记录`:`已执行 ${count} / ${total} 点 · ${Math.round(count/total*100)}%`):'等待任务开始';
 $('#report-progress').max=total||1;$('#report-progress').value=count;
 $('#report-stats').innerHTML=stats(recording?[['累计接收',task.samples.length],['已收到点数',count],['品质异常',failed],['未收到点数',Math.max(0,total-count)]]:[['已通过',passed],['异常',failed],['未执行',Math.max(0,total-count)],['通过率（已执行）',count?Math.round(passed/count*100)+'%':'—']]);
 $('#report-attention').hidden=!failed;
 $('#report-attention-title').textContent=`${failed} 个异常点位需要核查`;
 $('#report-attention-text').textContent=recording?'核对上送品质和通信通道；接收记录不代表人工验收结论。':'先检查异常原因与点位映射，再回到工作台确认通信状态并复测。';
 const headers=recording?['IOA','点名','类型','接收值','品质','状态','异常原因','源端时标','']:['IOA','点名','类型','测试值','实际值','结果','异常原因','执行时间',''];
 $$('.report-detail thead th').forEach((cell,index)=>cell.textContent=headers[index]);
 $('#report-result-tabs [data-result="通过"]').hidden=recording;
 const rows=visibleReportRows();
 $('#report-visible-count').textContent=`显示 ${rows.length} / ${count} 条`;
 $('#report-rows').innerHTML=rows.map(r=>`<tr><td>${r.ioa}</td><td>${escapeHtml(r.name)}</td><td>${r.type}</td><td>${escapeHtml(r.value)}</td><td>${escapeHtml(recording?r.quality:r.actual)}</td><td><span class="result-tag ${r.status==='通过'?'pass':r.status==='异常'?'fail':''}">${recording?escapeHtml(r.status):r.status==='通过'?'✓ 通过':'! 异常'}</span></td><td class="${r.status==='异常'?'bad':'muted'}">${r.reason}</td><td>${r.time}</td><td><button data-report-detail="${r.ioa}" data-report-type="${r.type}">详情</button></td></tr>`).join('')||(count?'<tr><td colspan="9" class="report-no-match">没有符合筛选条件的结果</td></tr>':'');
 $('#report-empty').hidden=!!count;$('#export').disabled=!count;
 $('#report-empty strong').textContent=recording?'还没有接收记录':'还没有执行结果';
 $('#report-empty p').textContent=recording?'开始记录并接收 104 来报后，再结束本次记录。':'在数据模拟工作台开始任务，结果会实时汇总到这里。';
 $('.report-note').textContent=recording?'演示接收记录，不表示人工验收通过。导出包含本次全部样本，不受列表筛选影响。':'演示报告 · 不代表真实设备验收结果。导出包含本轮全部已执行记录，不受列表筛选影响。';
 $$('#report-result-tabs button').forEach(b=>{b.classList.toggle('selected',b.dataset.result===report.filter);b.setAttribute('aria-pressed',String(b.dataset.result===report.filter))});
}
$('#report-result-tabs').onclick=e=>{const b=e.target.closest('[data-result]');if(b){report.filter=b.dataset.result;renderReport()}};
$('#report-search').oninput=renderReport;$('#report-type').onchange=renderReport;
$('#report-clear').onclick=()=>{report.filter='all';$('#report-search').value='';$('#report-type').value='all';renderReport()};
$('#report-show-failed').onclick=()=>{report.filter='异常';$('#report-search').value='';$('#report-type').value='all';renderReport();$('.report-detail').scrollIntoView({block:'start'})};
$('#report-rows').onclick=e=>{const b=e.target.closest('[data-report-detail]');if(!b)return;const r=reportRows().find(x=>x.ioa===+b.dataset.reportDetail&&x.type===b.dataset.reportType),recording=!!report.task?.recordingOnly;if(!r)return;const fields=recording?[['IOA',r.ioa],['类型',r.type],['接收值',r.value],['品质',r.quality],['状态',r.status],['异常原因',r.reason],['源端时标',r.time]]:[['IOA',r.ioa],['类型',r.type],['测试值',r.value],['实际值',r.actual],['结果',r.status],['异常原因',r.reason],['执行时间',r.time]];modal((recording?'接收详情 · ':'执行详情 · ')+r.name,`<div class="mapping-detail">${fields.map(([k,v])=>`<p><span>${k}</span><strong>${escapeHtml(v)}</strong></p>`).join('')}</div><p class="muted">${recording?'该记录为接收样本，不代表人工验收结论。':r.status==='异常'?'建议检查映射、通信链路和超时设置，随后回到工作台复测。':'本次演示记录与测试值一致。'}</p>`)};
$('#export').onclick=()=>{
 const recording=!!report.task?.recordingOnly,records=recording?report.task.samples:state.results;
 if(!records.length)return toast(recording?'请先记录接收样本':'请先执行任务');
 const csvCell=v=>'"'+String(v??'').replace(/"/g,'""')+'"';
 const rows=[['演示报告（非真实验收结果）'],['工程','500kV 示例变电站'],['模式',report.task?.mode],['任务状态',report.task?.status],['开始时间',report.task?.started],['计划点数',report.task?.total],recording?['IOA','点名','类型','接收值','品质','状态','异常原因','源端时标']:['IOA','点名','类型','测试值','实际值','结果','异常原因','执行时间'],...records.map(r=>[r.ioa,r.name,r.type,r.value,recording?r.quality:r.actual,r.status,r.reason,r.time])];
 const url=URL.createObjectURL(new Blob(['\uFEFF'+rows.map(row=>row.map(csvCell).join(',')).join('\r\n')],{type:'text/csv;charset=utf-8'}));const a=document.createElement('a');a.href=url;a.download='PointMatchGuide-演示报告.csv';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);log('已导出本轮全部 '+records.length+' 条演示记录','log.file');
};
loadDraft();if(state.directLink || usesDeviceLinks()) initializeDirectReceivers();if(usesDeviceLinks()) syncDeviceLinks();renderChannels();setDual(state.dual);renderIeds();renderImports();renderValidation();renderSimulationTabs();renderPoints();renderReport();updateConnection();navigate(location.hash.slice(1)||'network');

const themeChoices=[['standard','标准','palettemenu'],['light','浅色模式','sun'],['dark','深色模式','moon']];
let menuOwner=null;
function closeToolbarMenu(restore=false){$('#toolbar-menu').hidden=true;if(menuOwner){menuOwner.setAttribute('aria-expanded','false');if(restore)menuOwner.focus()}menuOwner=null}
function openToolbarMenu(id){
 const owner=$('#'+id);if(menuOwner===owner){closeToolbarMenu();return}closeToolbarMenu();menuOwner=owner;owner.setAttribute('aria-expanded','true');
 $('#toolbar-menu').innerHTML=id==='theme'?themeChoices.map(([value,label,icon])=>`<button data-theme-choice="${value}" aria-pressed="${document.body.dataset.theme===value}"><span class="menu-icon" style="--menu-icon:url('assets/${icon}.svg')" aria-hidden="true"></span><span>${label}</span><span class="menu-check" aria-hidden="true">${document.body.dataset.theme===value?'✓':''}</span></button>`).join(''):'<button data-help-action="update">软件更新（暂不可用）</button><button data-help-action="export">导出日志…</button><hr><button data-help-action="about">关于 PointMatchGuide</button>';
 $('#toolbar-menu').hidden=false;$('#toolbar-menu button').focus();
}
for(const id of ['theme','help']){$('#'+id).setAttribute('aria-expanded','false');$('#'+id).setAttribute('aria-controls','toolbar-menu');$('#'+id).onclick=()=>openToolbarMenu(id)}
document.addEventListener('click',e=>{if(!e.target.closest('.header-tools'))closeToolbarMenu()});
$('#toolbar-menu').onkeydown=e=>{if(e.key==='Escape'){e.preventDefault();closeToolbarMenu(true)}if(['ArrowDown','ArrowUp','Home','End'].includes(e.key)){e.preventDefault();const items=$$('#toolbar-menu button'),index=items.indexOf(document.activeElement);items[e.key==='Home'?0:e.key==='End'?items.length-1:(index+(e.key==='ArrowDown'?1:-1)+items.length)%items.length].focus()}};
function setPrototypeTheme(theme){document.body.dataset.theme=theme;try{localStorage.setItem('pmg-prototype-theme',theme)}catch{}}
try{const theme=localStorage.getItem('pmg-prototype-theme');document.body.dataset.theme=themeChoices.some(x=>x[0]===theme)?theme:'standard'}catch{document.body.dataset.theme='standard'}
$('#toolbar-menu').onclick=e=>{
 const choice=e.target.closest('[data-theme-choice]');if(choice){setPrototypeTheme(choice.dataset.themeChoice);closeToolbarMenu(true);return}
 const action=e.target.closest('[data-help-action]');if(!action)return;closeToolbarMenu();
 if(action.dataset.helpAction==='about')modal('关于 PointMatchGuide','<h3>PointMatchGuide 自动对点向导</h3><p>版本：1.2.0</p><p class="muted">网页交互原型 · 演示数据</p>');
 if(action.dataset.helpAction==='update')modal('软件更新','<p>当前版本：1.2.0</p><p>当前版本尚不支持软件内更新。请使用正式发布的安装包更新软件。</p>');
 if(action.dataset.helpAction==='export')showLogExport();
};
function showLogExport(){document.dispatchEvent(new CustomEvent('prototype-open-log-export'))}

// Review layout: protocol state is displayed once, in the bottom status bar.
function renderReviewProtocol(id,protocol,online){
 const element=$('#'+id);
 element.dataset.tone=online?'connected':'neutral';
 element.innerHTML=`<span class="review-protocol">${protocol}</span><span class="review-status-dot" aria-hidden="true"></span><span class="review-connection-status">${online?'已连接':protocol==='104'?'未连接':'未启动'}</span>`;
 element.setAttribute('aria-label',`${protocol}：${online?'已连接':protocol==='104'?'未连接':'未启动'}`);
 element.title='浏览器模拟通信状态，不连接真实设备';
}
function refreshReviewFooter(){
 const footer=$('#review-base-footer');
 if(!footer)return;
 const shared=!['站内远动校核','主厂站自动对点','顺序转发'].includes(state.tab);
 footer.hidden=$('#page-simulation').hidden||!shared;
 const progress=$('#run-progress').textContent.trim();
 const shown=progress&&!/^(就绪|待开始)/.test(progress);
 $('#review-base-progress').textContent=shown?progress:'';
 $('#review-base-progress').hidden=!shown;
}
function closeReviewFilters(except){
 $$('.review-filter-menu,.review-filter').forEach(menu=>{if(menu!==except)menu.open=false});
}
document.addEventListener('click',event=>closeReviewFilters(event.target.closest('details.review-filter-menu,details.review-filter')));
document.addEventListener('keydown',event=>{
 if(event.key!=='Escape')return;
 const opened=$$('details.review-filter-menu[open],details.review-filter[open]');
 opened.forEach(menu=>{menu.open=false;menu.querySelector('summary').focus()});
});
document.addEventListener('prototype-navigation',()=>{closeReviewFilters();refreshReviewFooter()});
document.addEventListener('prototype-task-change',refreshReviewFooter);
new MutationObserver(refreshReviewFooter).observe($('#run-progress'),{childList:true,characterData:true,subtree:true});
refreshReviewFooter();
