# Validate 模块设计（PointMatchGuide）

## 一、模块定位

Validate 是 PointMatchGuide 的核心业务模块。

它不是简单的"检查文件"，而是整个系统的**规则校核中心（Validation Engine）**。

所有静态校核、业务校核、通信校核、测试结果校核均由 Validate 完成。

Validate 不负责解析文件。

Validate 不负责通信。

Validate 的唯一职责就是：

> 根据统一 Point 模型执行各种规则校核，并生成标准化校核结果。

---

# 二、模块职责

Validate 模块负责：

* SCD 文件合法性校核
* RCD 文件合法性校核
* SCD 与 RCD 一致性校核
* 主站点表业务一致性校核
* 通信配置校核
* 自动对点结果校核
* 生成统一校核报告

所有校核结果均输出为统一的数据结构：

ValidateResult

供：

GUI

日志

Excel

PDF

HTML

统一使用。

---

# 三、总体架构

```text
Validate
│
├── ValidatorManager
│
├── validators
│      ├── ScdValidator
│      ├── RcdValidator
│      ├── MappingValidator
│      ├── PointTableValidator
│      ├── CommunicationValidator
│      └── TestResultValidator
│
├── rules
│      ├── RuleBase
│      ├── RuleIEDExist
│      ├── RuleReferenceExist
│      ├── RuleFCMatch
│      ├── RuleIOAUnique
│      ├── RulePointType
│      ├── RulePointName
│      ├── RuleCommunication
│      └── ...
│
└── report
       ├── ValidateResult
       ├── ValidateItem
       └── ReportGenerator
```

Validator 负责组织流程。

Rule 负责真正校核。

以后增加规则，只需要新增 Rule。

无需修改已有代码。

---

# 四、执行流程

```text
开始校核

↓

ValidatorManager

↓

ScdValidator

↓

RcdValidator

↓

MappingValidator

↓

PointTableValidator

↓

CommunicationValidator

↓

TestResultValidator

↓

ReportGenerator

↓

ValidateResult
```

---

# 五、SCD 校核

目的：

检查 SCD 本身是否符合 IEC61850 规范。

校核项：

1. IED 名称是否重复

2. IED IP 是否重复

3. AccessPoint 是否存在

4. Server 是否存在

5. LogicalDevice 是否存在

6. LogicalNode 是否存在

7. Reference 是否重复

8. FC 是否合法

9. 数据类型是否合法

10. 数据对象是否完整

输出：

Error

Warning

Info

---

# 六、RCD 校核

目的：

检查远动配置是否合法。

校核项：

1. IOA 是否重复

2. IOA 是否越界

3. ASDU 是否合法

4. 点类型是否合法

5. 通信参数是否合法

6. 引用格式是否合法

7. 是否存在重复映射

输出：

Error

Warning

---

# 七、SCD 与 RCD 一致性校核（核心）

目的：

检查远动配置是否与 SCD 数据模型一致。

校核规则：

Rule001

IED 是否存在

Rule002

LogicalDevice 是否一致

Rule003

LogicalNode 是否一致

Rule004

Reference 是否存在

Rule005

FC 是否一致

Rule006

数据类型是否一致

Rule007

点类型是否一致

Rule008

IOA 是否唯一

Rule009

是否存在孤儿点

Rule010

是否存在未配置点

Rule011

是否存在重复 Reference

Rule012

是否存在重复 IOA

输出：

一致性报告。

---

# 八、主站点表校核

目的：

检查主站点表是否与 Point 一致。

校核规则：

1. IOA 是否存在

2. 点号是否重复

3. 点名称是否一致

4. 点类型是否一致

5. 是否存在遗漏点

6. 是否存在重复点

输出：

业务一致性报告。

---

# 九、通信配置校核

校核内容：

IP 地址是否合法。

端口是否合法。

协议是否支持。

本机 IP 是否存在。

端口是否被占用。

是否存在重复 IP。

配置是否完整。

输出：

通信配置报告。

---

# 十、运行结果校核

启动模拟以后。

校核：

MMS 是否连接。

104 是否连接。

点是否发送成功。

是否收到确认。

后台是否收到数据。

发送值是否一致。

最终更新：

Point.test_result

并生成测试结果。

---

# 十一、统一校核结果

所有 Rule 均输出：

ValidateItem

最终汇总：

ValidateResult

GUI、日志、Excel、PDF 全部读取 ValidateResult。

任何 Rule 不允许直接操作界面。

---

# 十二、ValidateItem

建议字段：

* category（所属模块）
* level（Info / Warning / Error）
* code（规则编号）
* title（标题）
* description（详细描述）
* objectName（对象名称）
* suggestion（修复建议）

例如：

Code：

MAP001

Title：

Reference 不存在

Description：

RCD 中引用的数据点未在 SCD 中找到。

Suggestion：

重新检查 SCD 或重新生成 RCD。

---

# 十三、ValidateResult

建议字段：

* totalRuleCount
* passCount
* warningCount
* errorCount
* itemList

用于：

GUI 展示。

Excel 导出。

PDF 报告。

日志。

---

# 十四、Rule 设计

所有规则必须实现统一接口：

```cpp
class IValidateRule
{
public:
    virtual QString name() const = 0;

    virtual void validate(
        ProjectContext& context,
        ValidateResult& result) = 0;
};
```

所有 Rule 不允许：

解析 XML。

访问数据库。

弹出 UI。

Rule 只能：

读取 ProjectContext。

生成 ValidateItem。

---

# 十五、ProjectContext

Validate 不直接访问数据库。

所有数据均来自 ProjectContext。

ProjectContext 包含：

* Project
* CommunicationConfig
* 所有 IED
* 所有 Point
* 当前 SCD
* 当前 RCD
* 当前主站点表

Validate 模块只读访问 ProjectContext。

---

# 十六、设计原则

1. 所有校核规则独立实现。

2. Rule 之间不得互相依赖。

3. Rule 不允许修改业务数据。

4. Rule 只能生成校核结果。

5. GUI 不允许参与校核逻辑。

6. 所有错误必须有唯一错误码。

7. 所有校核结果必须支持导出。

8. 新增校核规则时，不允许修改已有 Rule。

9. Validator 负责组织流程，Rule 负责具体校核。

10. Validate 模块只依赖统一 Point 模型，不直接依赖 SCD、RCD、Excel Parser。

---

# 十七、未来可扩展

后续可新增：

* IEC61850 模型完整性校核
* IEC104 地址冲突校核
* GOOSE 配置校核
* SV 配置校核
* 网络拓扑校核
* 通信时序校核
* 自动修复建议
* AI 智能诊断
* 一键生成整改报告

整个 Validate 模块采用插件式 Rule 架构，新规则只需新增 Rule 类并注册即可，无需修改现有代码。
