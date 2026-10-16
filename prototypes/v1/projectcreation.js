'use strict';

(() => {
  const find = id => document.getElementById(id);
  let savedTheme = 'standard';
  try { savedTheme = localStorage.getItem('pmg-prototype-theme'); } catch { /* Use the standard theme. */ }
  document.body.dataset.theme = ['standard', 'light', 'dark'].includes(savedTheme) ? savedTheme : 'standard';
  // Descriptions mirror ProjectManagementState::modes(); file requirements mirror
  // docs/development/workflow.md. Creation and execution are separate gates.
  const modes = [
    {
      key: 'station_remote_check', name: '站内远动校核',
      icon: 'workflow',
      description: '模拟 61850 装置与 104 主站，校核远动机转发数据，并比对后台日志。',
      required: ['SCD', 'RCD'], optional: '主站点表用于后台核对',
      requiresScd: true, diagram: 'stationremotecheck.svg'
    },
    {
      key: 'master_station_simulation', name: '主站模拟预验收',
      icon: 'radiotower',
      description: '由继保仪或真实装置发点，本工具作为 104 主站接收与记录。',
      required: ['主站点表'], optional: 'SCD、RCD 可选，可无 SCD 创建',
      requiresScd: false, diagram: 'masterstationsimulation.svg'
    },
    {
      key: 'master_station_point_match', name: '主厂站自动对点',
      icon: 'network',
      description: '接收主站侧 104 数据，依据点表映射更新 61850 模型并转发。',
      required: ['SCD', 'RCD', '主站点表'], optional: '104 对端为主站对点模块',
      requiresScd: true, diagram: 'masterstationpointmatch.svg'
    },
    {
      key: 'sequence_forwarding', name: '顺序转发模式',
      icon: 'listordered',
      description: '按 RCD 遥信或遥测顺序更新 61850 数据，不执行 104 闭环验收。',
      required: ['SCD', 'RCD', '主站点表'], optional: '只建立 61850 通道，当前为手动批次',
      requiresScd: true, diagram: 'sequenceforwarding.svg'
    }
  ];
  const materialPurpose = { SCD: '装置模型与 IED', RCD: '远动点位与映射', 主站点表: '主站点位与名称', CIME: '辅助工程资料' };
  const view = { selected: 0, step: 0, scd: false, ieds: new Set([0, 1, 2]) };
  const names = ['IL2201 · 线路测控', 'PT2201 · 母线测控', 'BC2201 · 母联测控'];
  const mode = () => modes[view.selected];

  find('mode-grid').insertAdjacentHTML('beforeend', modes.map((item, index) => `
    <article class="mode-card${index === 0 ? ' selected' : ''}" data-card="${index}">
      <label class="mode-main" for="mode-${index}">
        <div class="mode-heading">
          <span class="mode-icon" aria-hidden="true"><span style="--mode-icon:url('assets/projectcreation/${item.icon}.svg')"></span></span>
          <div class="mode-title"><h2>${item.name}</h2></div>
          <input id="mode-${index}" type="radio" name="mode" value="${item.key}" aria-label="${item.name}" ${index === 0 ? 'checked' : ''}>
        </div>
        <p class="mode-description">${item.description}</p>
      </label>
      <div class="mode-bottom"><div class="materials-group"><div class="materials-row"><span class="materials-label">开始工作前必需</span><span class="materials">${item.required.map(material => `<span class="material-chip">${material}</span>`).join(' ')}</span></div><p class="materials-note">${item.optional}</p></div><button type="button" class="text-button" data-diagram="${index}" aria-label="查看${item.name}通信示意">通信示意<img src="../../src/resources/import/eye.svg" alt=""></button></div>
    </article>`).join(''));
  find('ied-options').innerHTML = names.map((name, index) => `<label><input type="checkbox" data-ied="${index}" checked>${name}</label>`).join('');

  function updateSummary() {
    find('selection-title').textContent = `已选：${mode().name}`;
    find('selection-note').textContent = mode().requiresScd
      ? '创建时导入 SCD 并选择 IED，其他资料可在创建后补齐。'
      : 'SCD 可选，可先创建空工程，再导入主站点表。';
  }

  function updateValidation() {
    const canFill = !mode().requiresScd || view.scd;
    find('metadata-fields').disabled = !canFill;
    const name = find('project-name').value.trim();
    const station = find('project-station').value.trim();
    const directory = find('project-directory').value.trim();
    const invalidName = /[<>:"/\\|?*]/.test(name) || /[. ]$/.test(name) || /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(name) || name === '.' || name === '..';
    let hint = '';
    if (!canFill) hint = '请先载入示例 SCD，读取工程信息并选择 IED。';
    else if (view.scd && view.ieds.size === 0) hint = '请至少选择一个 IED。';
    else if (!name || !station || !directory) hint = '填写工程名称、变电站和保存位置后即可创建。';
    else if (invalidName) hint = '请使用有效的工程名称，避免路径字符、保留名称或末尾的点。';
    else hint = mode().requiresScd || view.scd ? '创建时导入所选 IED；其余资料按当前模式的清单在创建后补齐。' : '创建后请导入主站点表，作为预验收基准。';
    find('form-hint').textContent = hint;
    find('create').disabled = !canFill || (view.scd && view.ieds.size === 0) || !name || !station || !directory || invalidName;
  }

  function updatePreparation() {
    find('selected-mode-name').textContent = mode().name;
    find('selected-mode-purpose').textContent = mode().description;
    const all = mode().key === 'master_station_simulation' ? ['主站点表', 'RCD', 'SCD', 'CIME'] : ['SCD', 'RCD', '主站点表', 'CIME'];
    find('preparation-list').innerHTML = all.map(material => {
      const required = mode().required.includes(material);
      let status = required ? (material === 'SCD' ? '创建时导入' : '创建后必需') : '可选';
      if (material === 'SCD' && view.scd) status = '已载入示例';
      const purpose = material === '主站点表' && mode().key === 'station_remote_check' ? '用于后台日志核对' : materialPurpose[material];
      return `<li class="${required ? 'required-material' : ''}"><div><strong>${material}</strong><small>${purpose}</small></div><span>${status}</span></li>`;
    }).join('');
    find('preparation-note').textContent = mode().key === 'sequence_forwarding'
      ? '按 RCD 点序展示主站点表中的点，由人员逐点触发。'
      : mode().key === 'master_station_simulation' ? 'RCD 用于辅助校核，不能代替主站点表；导入 CIME 仍需先有 SCD。'
      : mode().key === 'master_station_point_match' ? '请准备外部主站对点模块的通信信息，厂站侧执行记录与主站验收结论分别保留。'
      : '未使用后台核对时，可先用 SCD 和 RCD 完成站内闭环校核。';
  }

  function updateScd() {
    find('scd-file').value = view.scd ? '示例站220kV.scd（演示资料）' : '';
    find('scd-file').placeholder = mode().requiresScd ? '创建工程前需要 SCD 文件' : 'SCD 可选，可直接填写工程信息';
    find('scd-requirement').textContent = mode().requiresScd ? '创建时必需' : '可选';
    find('scd-guidance').textContent = mode().requiresScd ? '读取 SCD 中的工程信息，并勾选需要模拟的 IED。' : '本模式由真实设备发点。SCD 可用于补充工程资料，省略后也可创建。';
    find('clear-scd').hidden = !view.scd;
    find('ied-selection').hidden = !view.scd;
    find('load-scd').textContent = view.scd ? '重新载入示例' : '载入示例 SCD';
    find('ied-count').textContent = `已选 ${view.ieds.size} / ${names.length} 个 IED`;
    find('toggle-ieds').textContent = view.ieds.size === names.length ? '全不选' : '全选';
    document.querySelectorAll('[data-ied]').forEach(input => { input.checked = view.ieds.has(Number(input.dataset.ied)); });
    updatePreparation();
    updateValidation();
  }

  function showStep(step, focus = true) {
    view.step = step;
    find('mode-screen').hidden = step !== 0;
    find('info-screen').hidden = step !== 1;
    find('next').hidden = step !== 0;
    find('create').hidden = step !== 1;
    find('back').hidden = step !== 1;
    find('step-mode').toggleAttribute('aria-current', step === 0);
    find('step-info').toggleAttribute('aria-current', step === 1);
    find(step === 0 ? 'step-mode' : 'step-info').setAttribute('aria-current', 'step');
    find('form-intro').textContent = mode().requiresScd ? '先导入 SCD 并选择 IED，再确认工程信息和保存位置。' : '填写工程信息即可创建；SCD 可选，主站点表在创建后导入。';
    updateSummary();
    updateScd();
    window.scrollTo({ top: 0, behavior: 'instant' });
    if (focus) find(step === 0 ? 'mode-heading' : 'info-heading').focus({ preventScroll: true });
  }

  find('mode-grid').addEventListener('change', event => {
    if (event.target.name !== 'mode') return;
    view.selected = modes.findIndex(item => item.key === event.target.value);
    document.querySelectorAll('[data-card]').forEach(card => card.classList.toggle('selected', Number(card.dataset.card) === view.selected));
    updateSummary();
  });
  find('mode-grid').addEventListener('click', event => {
    const button = event.target.closest('[data-diagram]');
    if (!button) {
      const card = event.target.closest('[data-card]');
      if (card && !event.target.closest('label, input')) {
        card.querySelector('input[name=mode]').click();
      }
      return;
    }
    const item = modes[Number(button.dataset.diagram)];
    find('diagram-title').textContent = item.name;
    find('diagram-description').textContent = item.description;
    find('diagram-image').src = `assets/projectcreation/diagrams/${item.diagram}`;
    find('diagram-image').alt = `${item.name}模式架构示意图`;
    find('diagram-dialog').showModal();
  });
  find('next').addEventListener('click', () => showStep(1));
  find('back').addEventListener('click', () => showStep(0));
  find('change-mode').addEventListener('click', () => showStep(0));
  find('help').addEventListener('click', () => find('help-dialog').showModal());
  find('close-help').addEventListener('click', () => find('help-dialog').close());
  find('close-diagram').addEventListener('click', () => find('diagram-dialog').close());
  find('load-scd').addEventListener('click', () => {
    view.scd = true;
    view.ieds = new Set([0, 1, 2]);
    if (!find('project-name').value.trim()) find('project-name').value = '示例站远动校核';
    if (!find('project-station').value.trim()) find('project-station').value = '示例变电站';
    if (!find('project-voltage').value.trim()) find('project-voltage').value = '220 kV';
    updateScd();
  });
  find('clear-scd').addEventListener('click', () => { view.scd = false; updateScd(); });
  find('toggle-ieds').addEventListener('click', () => {
    view.ieds = view.ieds.size === names.length ? new Set() : new Set([0, 1, 2]);
    updateScd();
  });
  find('ied-options').addEventListener('change', event => {
    const index = Number(event.target.dataset.ied);
    if (event.target.checked) view.ieds.add(index); else view.ieds.delete(index);
    updateScd();
  });
  find('project-form').addEventListener('input', updateValidation);
  find('project-form').addEventListener('submit', event => {
    event.preventDefault();
    updateValidation();
    if (find('create').disabled) return;
    find('completion-project').textContent = find('project-name').value.trim();
    find('completion-mode').textContent = `工作模式：${mode().name}`;
    find('completion-files').textContent = `待导入：${mode().required.filter(material => !(material === 'SCD' && view.scd)).join('、')}`;
    find('complete-dialog').showModal();
  });
  find('complete-back').addEventListener('click', () => find('complete-dialog').close());
  find('complete-reset').addEventListener('click', () => { find('complete-dialog').close(); showStep(0); });
  showStep(0, false);
})();
