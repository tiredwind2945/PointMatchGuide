'use strict';
// Synthetic records for layout review; not a claim that uploaded files were checked.
const fileCheckData=[
 ['错误','SCD','SCD003','AccessPoint 缺失','PCS30CTRL','IED 记录 12','IED 未配置访问点，通信模型不完整。','补充访问点及服务端配置后，重新导出 SCD。'],
 ['错误','RCD','RCD001','IOA 重复','遥信 · 4028','记录 18、36','两条遥信使用同一个 IOA：4028。','核对点号分配，修正重复项后重新导入。'],
 ['错误','主站点表','PT004','点号重复','遥信 · 14027','遥信表 · 28、41 行','主站遥信点号 14027 重复，无法唯一定位。','在源点表中确认正确记录，修正重复点号。'],
 ['警告','SCD','SCD002','IED IP 重复','PCS10CTRL / PCS30CTRL','IED 记录 8、12','两个 IED 配置了相同的 IP 地址 192.0.2.21。','核对是否为预期共享地址，必要时修正通信配置。'],
 ['警告','SCD','SCD004','Reference 重复','PCS10CTRL/LLN0$ST$Beh$stVal','引用记录 67、92','快照中存在重复的数据引用。','核对重复配置，确保引用能够唯一识别。'],
 ['警告','主站点表','PT005','信号名称为空','遥测 · 16390','遥测表 · 16 行','该记录没有填写信号名称。','补充能够识别设备与测量量的名称。'],
 ['信息','SCD','SCD001','IED 名称唯一','全部 18 个 IED','—','已检查的 IED 名称未发现重复。','无需处理。'],
 ['信息','RCD','RCD001','IOA 唯一','遥测 · 6 点','—','本组遥测 IOA 未发现重复。','无需处理；该信息不代表整个 RCD 校验通过。'],
 ['信息','主站点表','PT001','文件存在','主站点表.xlsx','—','文件可读取，已进入内容检查。','文件存在不代表内容校验通过。'],
 ['信息','主站点表','PT002','遥信工作表存在','遥信表','工作表','已识别遥信数据工作表。','结合点号、名称等后续检查项核对。'],
 ['信息','主站点表','PT002','遥测工作表存在','遥测表','工作表','已识别遥测数据工作表。','结合点号、名称等后续检查项核对。'],
 ['信息','主站点表','PT002','遥控表为可选项','遥控表','—','本次未提供遥控数据，不作为文件错误。','如工程需要遥控校核，请补充对应数据。']
].map((r,id)=>Object.fromEntries(['level','source','code','title','object','location','description','suggestion'].map((k,i)=>[k,r[i]]).concat([['id',id]])));
const fileCheckColumns=[['level','级别',85],['source','文件类型',105],['title','检查项',190],['object','对象 / 点号',235],['location','行号 / 记录',155],['description','检查说明',330],['suggestion','处理建议',300]];
const fileCheckView={source:'',level:'',search:'',sort:'level',ascending:true,hidden:new Set()};
function visibleFileColumns(){return fileCheckColumns.filter(c=>!fileCheckView.hidden.has(c[0]));}
function fileCheckRows(){return (state.validated?fileCheckData:[]).filter(r=>(!fileCheckView.source||r.source===fileCheckView.source)&&(!fileCheckView.level||r.level===fileCheckView.level)&&Object.values(r).join(' ').toLowerCase().includes(fileCheckView.search.trim().toLowerCase())).sort((a,b)=>{const rank={错误:0,警告:1,信息:2};const order=fileCheckView.sort==='level'?rank[a.level]-rank[b.level]:a[fileCheckView.sort].localeCompare(b[fileCheckView.sort],'zh-CN',{numeric:true});return order*(fileCheckView.ascending?1:-1)||a.id-b.id;});}
function drawFileChecks(){
 const cols=visibleFileColumns(),rows=fileCheckRows();
 $('#filecheck-cols').innerHTML=cols.map(c=>`<col style="width:${c[2]}px">`).join('');
 $('#filecheck-table').style.width=cols.reduce((s,c)=>s+c[2],0)+'px';
 $('#filecheck-head').innerHTML=`<tr>${cols.map(([key,title])=>`<th scope="col" aria-sort="${fileCheckView.sort===key?(fileCheckView.ascending?'ascending':'descending'):'none'}"><button data-file-sort="${key}">${title}${fileCheckView.sort===key?(fileCheckView.ascending?' ↑':' ↓'):''}</button><span class="filecheck-grip" data-resize="${key}" title="拖动调整列宽"></span></th>`).join('')}</tr>`;
 $('#filecheck-rows').innerHTML=rows.map(r=>`<tr tabindex="0" data-file-detail="${r.id}" aria-label="${r.level} ${r.title}">${cols.map(([key])=>`<td title="${escapeHtml(r[key])}">${key==='level'?`<span class="result-tag ${r.level==='错误'?'fail':r.level==='警告'?'review':'neutral'}">${r.level}</span>`:key==='title'?`<button class="filecheck-detail" data-file-detail="${r.id}">${r.title}<small>${r.code}</small></button>`:escapeHtml(r[key])}</td>`).join('')}</tr>`).join('')||`<tr><td colspan="${cols.length}" class="filecheck-empty">${state.validated?'没有符合条件的检查记录，请调整筛选。':'尚未执行校验，请点击“开始校验”。'}</td></tr>`;
 $('#filecheck-visible').textContent=`显示 ${rows.length} / ${state.validated?fileCheckData.length:0} 条检查记录`;
 $('#filecheck-summary').innerHTML=['','错误','警告','信息'].map(level=>`<button data-file-level="${level}" aria-pressed="${fileCheckView.level===level}"><span>${level||'全部记录'}</span><strong class="filecheck-${level==='错误'?'error':level==='警告'?'warning':'normal'}">${state.validated?fileCheckData.filter(r=>!level||r.level===level).length:'—'}</strong></button>`).join('')+'<span>演示数据 · 信息不等于通过，过程日志不列入明细</span>';
 $('#filecheck-source').value=fileCheckView.source;$('#filecheck-level').value=fileCheckView.level;
}
function showFileCheck(id){const r=fileCheckData.find(row=>row.id===Number(id));if(!r)return;modal(`${r.code} · ${r.title}`,`<div class="detail-outcome"><span class="result-tag ${r.level==='错误'?'fail':r.level==='警告'?'review':'neutral'}">${r.level}</span><strong>${r.source}</strong><span class="muted">演示检查记录</span></div><dl class="filecheck-detail-grid"><dt>对象 / 点号</dt><dd>${escapeHtml(r.object)}</dd><dt>行号 / 记录</dt><dd>${escapeHtml(r.location)}</dd><dt>检查说明</dt><dd>${escapeHtml(r.description)}</dd></dl><div class="detail-advice"><strong>处理建议</strong><p>${escapeHtml(r.suggestion)}</p></div><p class="muted">此处行号为演示定位信息；正式接入时只展示后端提供的位置，不推算行号。</p>`);}
function showFileColumns(x,y){const menu=$('#filecheck-menu');menu.innerHTML='<strong>显示列</strong>'+fileCheckColumns.map(([key,title])=>`<label><input type="checkbox" data-file-column="${key}" ${fileCheckView.hidden.has(key)?'':'checked'} ${visibleFileColumns().length===1&&!fileCheckView.hidden.has(key)?'disabled':''}>${title}</label>`).join('')+'<button data-show-file-columns>显示全部列</button>';menu.hidden=false;menu.style.left=Math.max(8,Math.min(x,innerWidth-220))+'px';menu.style.top=Math.max(8,Math.min(y,innerHeight-menu.offsetHeight-8))+'px';$('#filecheck-columns').setAttribute('aria-expanded','true');}
function closeFileColumns(){$('#filecheck-menu').hidden=true;$('#filecheck-columns').setAttribute('aria-expanded','false');}
$('#filecheck-source').onchange=e=>{fileCheckView.source=e.target.value;drawFileChecks()};
$('#filecheck-level').onchange=e=>{fileCheckView.level=e.target.value;drawFileChecks()};
$('#filecheck-search').oninput=e=>{fileCheckView.search=e.target.value;drawFileChecks()};
$('#filecheck-summary').onclick=e=>{const b=e.target.closest('[data-file-level]');if(b){fileCheckView.level=b.dataset.fileLevel;drawFileChecks()}};
$('#filecheck-clear').onclick=()=>{Object.assign(fileCheckView,{source:'',level:'',search:''});$('#filecheck-search').value='';drawFileChecks()};
$('#filecheck-rows').onclick=e=>{const b=e.target.closest('button[data-file-detail]');if(b)showFileCheck(b.dataset.fileDetail)};
$('#filecheck-rows').ondblclick=e=>{const r=e.target.closest('tr[data-file-detail]');if(r)showFileCheck(r.dataset.fileDetail)};
$('#filecheck-rows').onkeydown=e=>{if(e.key==='Enter'&&e.target.matches('tr[data-file-detail]'))showFileCheck(e.target.dataset.fileDetail)};
$('#filecheck-head').onclick=e=>{const b=e.target.closest('[data-file-sort]');if(b){fileCheckView.ascending=fileCheckView.sort===b.dataset.fileSort?!fileCheckView.ascending:true;fileCheckView.sort=b.dataset.fileSort;drawFileChecks()}};
$('#filecheck-head').oncontextmenu=e=>{e.preventDefault();showFileColumns(e.clientX,e.clientY)};
$('#filecheck-columns').onclick=e=>{if(!$('#filecheck-menu').hidden){closeFileColumns();return}const rect=e.target.getBoundingClientRect();showFileColumns(rect.right-210,rect.bottom+6)};
$('#filecheck-menu').onchange=e=>{const key=e.target.dataset.fileColumn;if(!key)return;e.target.checked?fileCheckView.hidden.delete(key):fileCheckView.hidden.add(key);drawFileChecks();const rect=$('#filecheck-menu').getBoundingClientRect();showFileColumns(rect.x,rect.y)};
$('#filecheck-menu').onclick=e=>{if(e.target.closest('[data-show-file-columns]')){fileCheckView.hidden.clear();drawFileChecks();closeFileColumns()}};
document.addEventListener('click',e=>{if(!e.target.closest('#filecheck-menu,#filecheck-columns'))closeFileColumns()});document.addEventListener('keydown',e=>{if(e.key==='Escape')closeFileColumns()});
$('#filecheck-head').onpointerdown=e=>{const grip=e.target.closest('[data-resize]');if(!grip)return;e.preventDefault();const col=fileCheckColumns.find(c=>c[0]===grip.dataset.resize),start=e.clientX,width=col[2],index=visibleFileColumns().indexOf(col);grip.setPointerCapture(e.pointerId);grip.onpointermove=ev=>{col[2]=Math.max(75,Math.min(700,width+ev.clientX-start));$('#filecheck-cols').children[index].style.width=col[2]+'px';$('#filecheck-table').style.width=visibleFileColumns().reduce((s,c)=>s+c[2],0)+'px'};grip.onpointerup=()=>{grip.onpointermove=null;grip.onpointerup=null}};
window.renderFileValidation=()=>{
 const active=validation.tab==='文件校验';$('#filecheck-workspace').hidden=!active;
 if(active){$('#validation-summary').hidden=true;$('.workspace-heading>.muted').textContent='逐项检查 · 定位源文件问题';$('#validation-status').textContent=state.validated?'校验完成 · 存在文件错误，建议修复后再进行模拟 / 对点':'尚未执行校验';$('#validation-guidance').textContent=state.validated?'演示批次：文件错误 3 · 问题点 4 · 文件警告 3。以下展示文件检查记录，可按级别与来源定位。':'点击开始校验查看固定演示检查记录。';drawFileChecks();}
 else $('.workspace-heading>.muted').textContent=validation.tab==='一致性校验'?'逐点核对 · 定位关联差异':'文件与关联校验汇总';
 closeFileColumns();
};
if(new URLSearchParams(location.search).get('preview')==='files'){state.validated=true;validation.tab='文件校验';validation.time=new Date().toLocaleString('sv-SE');navigate('validation')}
renderValidation();
