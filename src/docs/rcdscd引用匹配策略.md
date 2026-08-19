# RCD/SCD IEC 61850 Reference 自动匹配策略

> 状态：现行需求与规则说明。
> 适用范围：RCD 点与 SCD 点的对点映射；P61850 模型匹配见 [P61850 模型引用匹配策略](p61850模型引用匹配策略.md)。

## 一、功能目标

实现 RCD 文件中的 IEC61850 Reference 与 SCD 文件中的 IEC61850 Reference 自动匹配。

由于不同厂家、不同工具生成的 Reference 格式存在差异：

* `$` 与 `.`
* 是否包含 cVal
* 是否包含 mag/f
* DA层级显示不同

不能采用简单字符串完全匹配。

系统需要采用多级匹配策略，并输出匹配等级和可信度。

---

# 二、Reference结构说明

IEC61850 Reference基本结构：

```
IED/LN$FC$DO.DA
```

例如：

```
CT3501AMEAS/CBMMXU1$MX$A.phsA.mag
```

其中：

| 部分  | 含义       |
| --- | -------- |
| IED | 智能电子设备名称 |
| LN  | 逻辑节点     |
| FC  | 功能约束     |
| DO  | 数据对象     |
| DA  | 数据属性     |

---

# 三、匹配流程

匹配按照优先级依次执行：

```
一级匹配
    |
    ↓
二级匹配
    |
    ↓
三级匹配
    |
    ↓
四级匹配
```

一旦高等级匹配成功，不再继续匹配。

---

# 四、一级匹配：Reference完整字符串匹配

## 规则

直接比较RCD和SCD原始Reference字符串。

例如：

RCD:

```
CT3501AMEAS/CBMMXU1$MX$A.phsA.cVal.mag.f
```

SCD:

```
CT3501AMEAS/CBMMXU1$MX$A.phsA.cVal.mag.f
```

完全一致。

结果：

```
MATCH_EXACT
```

匹配等级：

100%

---

# 五、二级匹配：Reference标准化匹配（主要匹配方式）

## 目的

解决不同厂家Reference格式差异。

例如：

RCD:

```
CT3501AMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f
```

SCD:

```
CT3501AMEAS/CBMMXU1$MX$A.phsA$mag
```

实际表示：

```
A相电流测量值
```

---

## 标准化规则

将Reference解析成：

```
IED

LN

FC

DO

DA路径
```

例如：

RCD：

```
CT3501AMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f
```

解析：

```
IED:
CT3501AMEAS

LN:
CBMMXU1

FC:
MX

DO:
A

DA:
phsA.cVal.mag.f
```

重新生成标准格式：

```
CT3501AMEAS/CBMMXU1$MX$A.phsA.cVal.mag.f
```

---

SCD：

```
CT3501AMEAS/CBMMXU1$MX$A.phsA$mag
```

解析：

```
IED:
CT3501AMEAS

LN:
CBMMXU1

FC:
MX

DO:
A

DA:
phsA.mag
```

标准化：

```
CT3501AMEAS/CBMMXU1$MX$A.phsA.mag
```

---

## 标准化比较规则

比较：

```
IED
LN
FC
DO
DA
```

其中：

* 分隔符差异忽略
* DA路径格式差异忽略

匹配结果：

```
MATCH_NORMALIZED
```

匹配等级：

95%

---

# 六、三级匹配：DA语义匹配

## 使用场景

不同厂家对 IEC61850 数据属性显示方式不同。

例如：

RCD:

```
A.phsA.cVal.mag.f
```

SCD:

```
A.phsA.mag
```

实际含义：

都是：

```
A相模拟量幅值
```

---

## DA等价规则

系统建立DA语义映射。

例如：

以下认为等价：

```
cVal.mag.f

cVal.mag.i

mag
```

统一归类：

```
AnalogValueMagnitude
```

---

比较：

```
IED

LN

FC

DO

DA语义类型
```

匹配结果：

```
MATCH_SEMANTIC
```

匹配等级：

90%

---

# 七、四级匹配：DO级弱匹配

## 使用场景

Reference信息不完整。

比较：

```
IED

LN

FC

DO
```

例如：

RCD：

```
CT3501AMEAS/CBMMXU1$MX$A
```

SCD：

```
CT3501AMEAS/CBMMXU1$MX$A.phsA.mag
```

结果：

```
MATCH_POSSIBLE
```

匹配等级：

70%

---

## 注意

DO级匹配不能自动确认。

原因：

一个DO下面可能存在多个DA。

例如：

```
MMXU1$MX$A

    phsA.mag

    phsA.ang

    phsB.mag

    phsC.mag
```

因此只能作为候选结果。

---

# 八、不匹配

经过以上规则仍无法匹配：

结果：

```
NOT_MATCH
```

---

# 九、匹配结果定义

数据库保存：

```
match_type

similarity
```

match_type：

| 值                | 说明             |
| ---------------- | -------------- |
| MATCH_EXACT      | 完整Reference匹配  |
| MATCH_NORMALIZED | 标准化Reference匹配 |
| MATCH_SEMANTIC   | 语义匹配           |
| MATCH_POSSIBLE   | 疑似匹配           |
| NOT_MATCH        | 未匹配            |

---

# 十、Reference标准化字段设计

SCD点表和RCD点表都保存：

## reference_raw

原始Reference。

例如：

```
CT3501AMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f
```

---

## reference_normalized

标准化Reference。

例如：

```
CT3501AMEAS/CBMMXU1$MX$A.phsA.cVal.mag.f
```

---

## reference_key

用于快速匹配的关键字段。

例如：

```
IED|LN|FC|DO|DA
```

内容：

```
CT3501AMEAS|
CBMMXU1|
MX|
A|
phsA.mag
```

---

# 十一、匹配优先级总结

```
1. 完整Reference匹配
        |
        ↓
2. 标准化Reference匹配
        |
        ↓
3. DA语义匹配
        |
        ↓
4. DO级候选匹配
        |
        ↓
5. 未匹配
```

---

# 十二、设计原则

1. 不使用简单startsWith作为主要匹配方式。
2. 不因为Reference前缀相同就认为是同一点。
3. 必须区分：

   * 遥测
   * 遥信
   * 遥控
4. 匹配结果需要保存等级，方便人工复核。
5. 原始Reference必须保留，方便问题追溯。

最终目标：

> 在保证准确性的前提下，兼容不同厂家SCD/RCD Reference格式差异，实现自动、高可靠的IEC61850点位匹配。
