请为项目实现一个独立的 SCD CommunicationParser 模块，用于解析 SCD 文件中的网络通信配置。

## 一、目标

新增一个 CommunicationParser 类，专门负责解析 SCD 文件中的 Communication 节点。

要求：

- 不负责解析 IED、LN、DO、DA 等数据模型
- 不负责解析点表
- 不负责业务逻辑
- 仅负责解析网络通信配置

后续网卡配置、IED模拟、网络拓扑等功能都使用该模块提供的数据。

----------------------------------------

## 二、建议目录结构

src/
    parser/
        CommunicationParser.h
        CommunicationParser.cpp

models/
    CommunicationInfo.h

----------------------------------------

## 三、数据结构

struct AddressInfo
{
    QString ip;
    QString subnet;
    QString gateway;
    QString mac;
};

struct ConnectedAPInfo
{
    QString iedName;
    QString apName;

    AddressInfo address;
};

struct SubNetworkInfo
{
    QString name;
    QString type;

    QList<ConnectedAPInfo> connectedAPs;
};

struct CommunicationInfo
{
    QList<SubNetworkInfo> subnetworks;
};

----------------------------------------

## 四、类设计

class CommunicationParser
{
public:

    bool parse(const QDomElement& communicationElement);

    const CommunicationInfo& communication() const;

    void clear();

private:

    CommunicationInfo m_info;

    bool parseSubNetwork(const QDomElement&);

    bool parseConnectedAP(
        const QDomElement&,
        SubNetworkInfo&);

    void parseAddress(
        const QDomElement&,
        AddressInfo&);
};

说明：

parse() 负责解析整个 Communication 节点。

不要负责打开 XML 文件。

SCD 文件已经由外部加载完成。

调用方式类似：

QDomDocument doc;

......

QDomElement communication =
    root.firstChildElement("Communication");

CommunicationParser parser;

parser.parse(communication);

CommunicationInfo info =
    parser.communication();

----------------------------------------

## 五、解析逻辑

遍历：

Communication

↓

SubNetwork

读取：

name
type（允许为空）

↓

ConnectedAP

读取：

iedName
apName

↓

Address

↓

遍历所有 P 节点

根据 type 保存：

IP

↓

address.ip

IP-SUBNET

↓

address.subnet

IP-GATEWAY

↓

address.gateway

MAC-Address

↓

address.mac

其它类型忽略。

----------------------------------------

## 六、注意事项

1.

SubNetwork.type 不是必须属性。

不存在时：

type=""

不要报错。

----------------------------------------

2.

Address 节点可能不存在。

允许。

----------------------------------------

3.

IP 可能不存在。

例如：

GOOSE

SV

只有 MAC。

属于正常情况。

----------------------------------------

4.

一个 SubNetwork

可以有多个 ConnectedAP。

全部保存。

----------------------------------------

5.

一个 IED

可能出现在多个 SubNetwork。

不要去重。

保持 XML 原始结构。

----------------------------------------

6.

不要在解析器中增加任何业务判断。

例如：

不要判断：

8-MMS=A网

8-GOOSE=B网

这些属于业务层。

CommunicationParser 仅负责解析。

----------------------------------------

## 七、错误处理

如果：

Communication 节点不存在

返回 false。

否则返回 true。

遇到未知 P type：

忽略即可。

不要报错。

----------------------------------------

## 八、编码要求

使用 Qt XML（QDomDocument）。

代码风格与现有项目一致。

适当拆分函数，避免 parse() 过长。

不要使用全局变量。

不要加入日志、数据库或 UI 代码。

CommunicationParser 仅作为底层 XML 解析模块。
