'use strict';
// Fixed, synthetic review data. This prototype never reads or changes real mappings.
const coherenceColumns=[['point','RCD 点号',100],['name','RCD 点名',235],['result','结果',100],['reason','主要原因',195],['type','类型',75],['ied','IED 名称',135],['rcd','RCD Reference',300],['scd','SCD Reference',300],['masterPoint','主站点号',105],['masterName','主站点名',230],['ioa','IOA',90]];
const coherenceData=Array.from({length:24},(_,i)=>{
 const point=4028-i, type=i<18?'遥信':'遥测',ied=['C_G5006X','PCS10CTRL','PCS30CTRL'][i%3];
 const name=type==='遥信'?['安全稳定控制装置B装置异常','5011开关控制回路断线','本体智能终端运行异常','线路保护装置通信中断','5011开关合位','5011开关分位'][i%6]:['A相电流','B相电流','C相电流','有功功率','无功功率','母线电压'][i-18];
 const rcd=`${ied}/BinInGGIO${i%3+1}$ST$Ind${i+1}$stVal`;
 const result=i<4?'失败':i<20?'通过':i<22?'人工确认':i===22?'合成点':'网关监视';
 const reason=i===0?'无主站关联':i===1?'无 SCD 关联':i===2?'引用不一致':i===3?'名称不一致':result==='通过'?'各级关联一致':result==='人工确认'?'待现场确认':result==='合成点'?'独立分类，不计入通过率':'监视用途，不计入通过率';
 return {point:String(point),name,type,ied,rcd,scd:i===1?'未关联':i===2?rcd.replace('Ind3','Ind8'):rcd,masterPoint:i===0?'未关联':String(10000+point),masterName:i===0?'未关联':i===3?'线路保护装置运行异常':name,ioa:i===0?'—':String(16384+i),result,reason};
});
const coherenceView={type:'全部',result:'全部结果',reason:'',search:'',filters:{},sort:'point',ascending:false,showFilters:false};
const resultClass=result=>({'通过':'pass','失败':'fail','人工确认':'review','合成点':'neutral','网关监视':'neutral'}[result]||'pending');
function coherenceRows(){return coherenceData.filter(row=>(coherenceView.type==='全部'||row.type===coherenceView.type)&&(coherenceView.result==='全部结果'||row.result===coherenceView.result)&&(!coherenceView.reason||row.reason===coherenceView.reason)&&Object.values(row).join(' ').toLowerCase().includes(coherenceView.search.toLowerCase())&&Object.entries(coherenceView.filters).every(([key,value])=>row[key].toLowerCase().includes(value.toLowerCase()))).sort((a,b)=>String(a[coherenceView.sort]).localeCompare(String(b[coherenceView.sort]),'zh-CN',{numeric:true})*(coherenceView.ascending?1:-1));}
function drawCoherenceRows(){
 const rows=state.validated?coherenceRows():[];
 $('#coherence-rows').innerHTML=rows.map(row=>`<tr data-point="${row.point}" tabindex="0" aria-label="${row.point} ${escapeHtml(row.name)} ${row.result}">${coherenceColumns.map(([key])=>`<td title="${escapeHtml(row[key])}">${key==='result'?`<span class="result-tag ${resultClass(row.result)}">${row.result}</span>`:key==='point'?`<button class="point-link" data-detail="${row.point}">${row.point}</button>`:`<span class="${(key==='scd'&&row.scd!==row.rcd)||(key==='masterName'&&row.masterName!==row.name)?'reference-difference':''}">${escapeHtml(row[key])}</span>`}</td>`).join('')}</tr>`).join('')||`<tr><td colspan="11" class="coherence-empty">${state.validated?'没有符合条件的点位，请调整或清空筛选。':'尚未执行校验，点击上方“开始校验”查看演示结果。'}</td></tr>`;
 $('#coherence-visible').textContent=`显示 ${rows.length} / ${state.validated?24:0} 点 · 遥信 ${rows.filter(r=>r.type==='遥信').length} · 遥测 ${rows.filter(r=>r.type==='遥测').length}`;
 $('#coherence-result').value=coherenceView.result;
 $$('#coherence-types button').forEach(b=>{b.classList.toggle('selected',b.dataset.type===coherenceView.type);b.setAttribute('aria-pressed',String(b.dataset.type===coherenceView.type))});
 $$('#coherence-metrics button').forEach(b=>{b.classList.toggle('active',b.dataset.result===coherenceView.result);b.setAttribute('aria-pressed',String(b.dataset.result===coherenceView.result))});
 $$('#coherence-reasons button').forEach(b=>b.classList.toggle('active',b.dataset.reason===coherenceView.reason));
}
function renderCoherence(){
 const active=validation.tab==='一致性校验';
 $('#validation-summary').hidden=active;$('#coherence-workspace').hidden=!active;
 $('#validation-issues').hidden=true;
 $('#validation-status').textContent=state.validated?'校验完成 · 存在关联差异，建议修复后再进行模拟 / 对点':'尚未执行校验';
 $('#validation-guidance').textContent=state.validated?'演示批次：24 个点已处理，4 个失败点、2 个人工确认点。结果仅供界面评审。':'当前为交互原型，校验后展示固定演示点位，不执行真实文件解析。';
 $('#coherence-metrics').innerHTML=[['全部结果','处理完成',24],['通过','通过',16],['失败','失败',4],['人工确认','人工确认',2],['合成点','合成点',1],['网关监视','网关监视',1]].map(([result,label,count])=>`<button data-result="${result}" class="metric-${resultClass(result)}"><span>${label}</span><strong>${state.validated?count:'—'}</strong></button>`).join('')+`<div class="coherence-rate"><span>判定通过率 <strong>${state.validated?'80.0%':'—'}</strong></span><small>${state.validated?'16 / 20 个参与判定点':'等待校验'} · 人工确认 / 合成点 / 网关监视不计入</small></div>`;
 $('#coherence-reasons').innerHTML='<span>失败原因</span>'+['无主站关联','无 SCD 关联','引用不一致','名称不一致'].map(reason=>`<button data-reason="${reason}">${reason} <b>${state.validated?1:'—'}</b></button>`).join('')+'<small>本例按主要原因互斥统计</small>';
 drawCoherenceRows();
}
$('#coherence-cols').innerHTML=coherenceColumns.map(([,label,width])=>`<col style="width:${width}px">`).join('');
$('#coherence-table').style.width=coherenceColumns.reduce((sum,c)=>sum+c[2],0)+'px';
$('#coherence-head').innerHTML=`<tr>${coherenceColumns.map(([key,label],i)=>`<th scope="col"><button data-sort="${key}">${label}<span class="sort-indicator">${i===0?' ↓':''}</span></button><span class="col-grip" data-column="${i}" title="拖动调整列宽"></span></th>`).join('')}</tr><tr id="coherence-column-filters" hidden>${coherenceColumns.map(([key,label])=>`<th><input data-column-filter="${key}" placeholder="过滤" aria-label="过滤${label}"></th>`).join('')}</tr>`;
$('#scope-toggle').onclick=()=>{const open=$('#validation-files').hidden;$('#validation-files').hidden=!open;$('#scope-toggle').textContent=open?'收起范围':'展开范围';$('#scope-toggle').setAttribute('aria-expanded',String(open))};
$('#coherence-types').onclick=e=>{const b=e.target.closest('[data-type]');if(b){coherenceView.type=b.dataset.type;drawCoherenceRows()}};
$('#coherence-result').onchange=e=>{coherenceView.result=e.target.value;coherenceView.reason='';drawCoherenceRows()};
$('#coherence-search').oninput=e=>{coherenceView.search=e.target.value;drawCoherenceRows()};
$('#coherence-metrics').onclick=e=>{const b=e.target.closest('[data-result]');if(b){coherenceView.result=b.dataset.result;coherenceView.reason='';drawCoherenceRows()}};
$('#coherence-reasons').onclick=e=>{const b=e.target.closest('[data-reason]');if(b){coherenceView.reason=coherenceView.reason===b.dataset.reason?'':b.dataset.reason;coherenceView.result=coherenceView.reason?'失败':'全部结果';drawCoherenceRows()}};
$('#coherence-filter-toggle').onclick=()=>{coherenceView.showFilters=!coherenceView.showFilters;$('#coherence-column-filters').hidden=!coherenceView.showFilters;$('#coherence-filter-toggle').setAttribute('aria-expanded',String(coherenceView.showFilters))};
$('#coherence-head').oninput=e=>{if(e.target.dataset.columnFilter){coherenceView.filters[e.target.dataset.columnFilter]=e.target.value;drawCoherenceRows()}};
$('#coherence-head').onclick=e=>{const b=e.target.closest('[data-sort]');if(b){coherenceView.ascending=coherenceView.sort===b.dataset.sort?!coherenceView.ascending:true;coherenceView.sort=b.dataset.sort;$$('#coherence-head .sort-indicator').forEach(el=>el.textContent='');b.querySelector('span').textContent=coherenceView.ascending?' ↑':' ↓';drawCoherenceRows()}};
$('#coherence-clear').onclick=()=>{Object.assign(coherenceView,{type:'全部',result:'全部结果',reason:'',search:'',filters:{}});$('#coherence-search').value='';$$('[data-column-filter]').forEach(el=>el.value='');drawCoherenceRows()};
function showCoherenceDetail(point){const row=coherenceData.find(r=>r.point===point);if(!row)return;modal(`点位 ${point} · 关联核对`, `<div class="detail-outcome"><span class="result-tag ${resultClass(row.result)}">${row.result}</span><strong>${escapeHtml(row.reason)}</strong><span class="muted">演示数据</span></div><div class="comparison-grid">${[['RCD 原始点位',[['点号',row.point],['点名',row.name],['类型',row.type],['Reference',row.rcd]]],['SCD 关联',[['IED',row.ied],['Reference',row.scd]]],['主站关联',[['点号',row.masterPoint],['点名',row.masterName],['IOA',row.ioa]]]].map(([title,fields])=>`<section><h3>${title}</h3>${fields.map(([key,value])=>`<p><small>${key}</small><span>${escapeHtml(value)}</span></p>`).join('')}</section>`).join('')}</div><div class="detail-advice"><strong>处理建议</strong><p>${row.result==='通过'?'各级关联一致，可继续核对下一点。':row.result==='失败'?'核对工程版本与对应字段，修正源文件或映射关系后重新导入并校验。':'此点独立分类；请按业务用途核对，不将其直接计为通过。'}</p></div><p class="muted">可选择文本复制。此预览不修改真实映射、不产生验收报告。</p>`);}
$('#coherence-rows').onclick=e=>{const b=e.target.closest('[data-detail]');if(b)showCoherenceDetail(b.dataset.detail)};
$('#coherence-rows').ondblclick=e=>{const row=e.target.closest('[data-point]');if(row)showCoherenceDetail(row.dataset.point)};
$('#coherence-rows').onkeydown=e=>{if(e.key==='Enter'&&!e.target.closest('button')){const row=e.target.closest('[data-point]');if(row)showCoherenceDetail(row.dataset.point)}};
$('#coherence-head').onpointerdown=e=>{const grip=e.target.closest('.col-grip');if(!grip)return;e.preventDefault();const index=+grip.dataset.column,col=$$('#coherence-cols col')[index],start=e.clientX,width=parseFloat(col.style.width);grip.setPointerCapture(e.pointerId);grip.onpointermove=event=>{const next=Math.max(70,Math.min(600,width+event.clientX-start));col.style.width=next+'px';coherenceColumns[index][2]=next;$('#coherence-table').style.width=coherenceColumns.reduce((sum,c)=>sum+c[2],0)+'px';$('#coherence-table').style.setProperty('--point-width',coherenceColumns[0][2]+'px')};grip.onpointerup=()=>{grip.onpointermove=null;grip.onpointerup=null}};
if(new URLSearchParams(location.search).get('preview')==='coherence'){state.validated=true;validation.tab='一致性校验';validation.time=new Date().toLocaleString('sv-SE');navigate('validation')}
renderValidation();
