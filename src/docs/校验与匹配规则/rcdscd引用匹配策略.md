# RCD/SCD 引用匹配策略

- 状态：现行实现
- 适用版本：当前主分支
- 对应模块：`projectdata/matching/refmatcher.*`、`projectdata/mapping/mappingrebuild.*`、`projectdata/validate/signalreferencecheck.*`；`store/pointdata/mappingstore.*` 只负责映射持久化。
- 最后核对日期：2026-08-31

## 范围与引用结构

所有自动映射以 RCD 为核心；静态跨文件校验与一致性页面只校验遥信、遥测。
P61850 运行时模型查找是另一套策略，见 [P61850 模型引用匹配策略](p61850模型引用匹配策略.md)。

MMS 引用结构为 `域/LN$FC$DO$DA...`。域通常由 IED 名与 LDevice inst 拼接，
不能直接把斜线前全部内容作为 IED 名。例如：

```text
C_B5011XMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f
IED = C_B5011X，LD = MEAS，LN = CBMMXU1，FC = MX
```

IED/LD 存在性以解析、入库的设备元数据和点引用域建立索引。
SCD 点集中找不到某个域时，区分未知 IED 与可能的逻辑设备域问题；
仅凭现有点集不能断言未收录的 LD 一定不存在于原始 XML。

## 唯一完整匹配

`RefMatcher::Index` 为一批 SCD 建立规范引用和对象祖先索引。
DO/DA 路径中的 `.` 与 `$` 统一比较，其余名称、层级和 FC 必须保持完整。
旧式斜线/点分引用只做完整相等比较，FC 从已解析记录取得。

| 结果 | 含义 | 自动关联/校验 |
| --- | --- | --- |
| Exact | 唯一完整原始引用相等 | 可自动关联 |
| Normalized | 唯一完整引用仅属性分隔符不同 | 可自动关联 |
| Partial | 只有一个祖先/后代对象候选，或仅到 DO 的引用 | 不关联，报告待确认 |
| Ambiguous | 多个规范引用记录或多个对象候选 | 不选第一条，报告候选数及示例 |
| Missing | 没有完整或上下级对象候选 | 报告缺失/域问题 |
| Invalid | 无法识别的引用 | 报告未识别 |

`Alm1` 不匹配 `Alm10`；不同相别、不同叶子和不同 FC 不可混用。
不删掉 `cVal`、`mag`、`f/i`，也不把 `general` 与 `stVal` 自动视为同一叶子。
缺省 DA 由 PowerComm::Data 根据 SCD 类型模板补全。兼容旧工程中 `da_name`
未同步回填但 Reference 已明确包含标准值叶子的记录：ST 仅识别 `stVal/general`，
MX 仅识别 `mag.f/mag.i`；不会凭路径层数把任意 SDO 猜成值叶子。

映射重建对唯一完整匹配才写入 SCD id；原来的自动误关联会被清空，
RCD 核心行继续保留。人工映射不覆盖，但页面自动校验仍会检查其引用；
用户显式“人工确认”保留独立人工结论，不等于自动规则通过。

## 引用类别和校验

文件校验与一致性工作线程共同调用 `checkSignalReference`：

- 普通点：检查完整唯一匹配，遥信对应 ST、遥测对应 MX；规范化匹配同样检查 FC。
- 合成点：已解析出子信号，或父引用为 `NULL` / `DST...` 标识。
  不凭点名中“合成”文字免检；无已解析子信号则失败。每个已展开叶子都要验证。
  遥信公式可依赖 MX 子信号，不强制子信号跟随父点类型。
- 网关监视：目前明确支持 `Gate.LD0.<IED>.netAErr/netBErr`。
  检查被监视 IED 存在，父点类型应为遥信，不要求存在独立 SCD 点。
- 未识别引用：明确报告错误，不自动按合成点或网关点放行。

合成点同时检查解析器的公式静态诊断及全部叶子引用：未知参与量、语法错误、
循环依赖或无法展开均失败。合法共享子公式不当作循环。这里只检查完整性，不执行公式，
也不证明业务逻辑或运行时值正确。网关监视只验证设备存在，不验证网络实时状态。
两类成功结论单独显示和统计，不计入普通点自动通过率；
任一检查失败则计入失败，显示具体子信号或目标设备。

页面还检查实际所选 SCD 关联与唯一候选相符；导入主站点表后继续检查主站
点号、IOA、类型与名称，未导入时不要求主站信息。

## 测试

测试目标放在 `src/test/tests.cmake`，仅在 `BUILD_TESTING=ON` 时加入，
不改变主程序默认构建顺序：

- `pmg_corelogic_test`：规范化、域识别、部分匹配、重复候选及边界。
- `pmg_staticreference_test`：真实 RCD 解析到文件校验的集成，及共享规则结果一致性；
  可追加 SCD 路径和 RCD 路径执行离线样本冒烟。
- `pmg_coherencecheckworker_test`：两源/三源、合成子信号、网关、错误 FC、旧映射。
- `pmg_mappingrebuild_test`：SQLite 自动关联、歧义不选首条、重建和人工映射保护。
- `pmg_staticvalidation_ui_compile_test`：校验 Controller、表单及导出器接口编译回归。
- `pmg_staticvalidationstate_test`：批次世代、未完成门槛、零基主站点号、导出对齐及失败反馈。

RCD 的公式诊断随导入落库；SCD 同时保存按模板解析出的 DA 路径。
未解析的对象/子对象只能部分匹配，不因字符串完全相等而放行。旧工程若 Reference
本身已明确包含上述标准值叶子，无需因 `da_name` 为空而重新导入；其余错误或不完整引用
仍需重新导入修正。新元数据采用当前新库结构，不对历史工程库自动迁移。
